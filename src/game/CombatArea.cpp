// Our own code, first written in our fork of Follower Tactics (branch helpup-prompt).
#include "game/CombatArea.h"

#include "core/Rearm.h"
#include "game/Addresses.h"
#include "game/Log.h"
#include "game/Party.h"
#include "game/PlayTime.h"
#include "game/RunMode.h"
#include "game/Settings.h"

#include <algorithm>
#include <cstddef>
#include <mutex>
#include <vector>

namespace fhu::game
{
namespace
{

// CombatAreaReference, as its constructor lays it out: read on 1.6.1170
// (44462, field for field, 2026-12-04) and the same on 1.5.97 (43261). The
// engine's own
// constructor builds ours (Make); the layout is here to find ours again on
// a controller's list, to aim it at someone else and to turn it off. The
// fields the engine updates -- the centre from the reference every
// `interval` seconds -- are left to it.
struct Area
{
    void *vtable;                     // 00
    std::uint32_t refCount;           // 08
    std::uint32_t pad0C;              // 0C
    RE::CombatController *controller; // 10
    const void *owner;                // 18 - the procedure that made it; ours is the address of g_ours
    float updatedAt;                  // 20
    float interval;                   // 24
    std::int32_t priority;            // 28 - the default area 1, Hold Position 3
    bool valid;                       // 2C
    bool enabled;                     // 2D
    std::uint16_t pad2E;              // 2E
    RE::NiPoint3 centre;              // 30
    std::uint32_t pad3C;              // 3C
    void *space;                      // 40 - the worldspace outdoors, the cell indoors
    float radius;                     // 48
    std::uint32_t pad4C;              // 4C
    std::uint32_t reference;          // 50 - the handle the centre follows
    float refreshedAt;                // 54
    float refresh;                    // 58
    std::uint32_t pad5C;              // 5C
};
static_assert(offsetof(Area, controller) == 0x10);
static_assert(offsetof(Area, owner) == 0x18);
static_assert(offsetof(Area, priority) == 0x28);
static_assert(offsetof(Area, enabled) == 0x2D);
static_assert(offsetof(Area, centre) == 0x30);
static_assert(offsetof(Area, radius) == 0x48);
static_assert(offsetof(Area, reference) == 0x50);
static_assert(sizeof(Area) == 0x60);

// Above Hold Position's 3: the walk to someone down outranks a post.
constexpr std::int32_t kPriority = 4;

// Its address marks an area as ours.
const std::uint8_t g_ours = 0;

enum class State : std::uint8_t
{
    Ready,
    Off
};

State g_state = State::Off;
bool g_layoutConfirmed = false;
std::uintptr_t g_referenceVtable = 0;
std::uintptr_t g_standardVtable = 0;

// Once, whoever asks first.
std::once_flag g_read;

// Everyone an area of ours was made on, by handle: who to visit before a
// save (OrphanAllAreas). Game thread.
std::vector<RE::ActorHandle> g_drawn;

// stability-14: each helper's area as last seen during a run -- whether the
// engine still counted it -- and when to put it back (core/Rearm.h).
// A run starts when the area is aimed while it was off, on another
// controller, or never seen. Game thread.
struct Looked
{
    std::uint32_t id{0};
    const RE::CombatController *controller{nullptr};
    RearmState rearm;
};
std::vector<Looked> g_looked;

// The areas a save left switched off and unmarked (OrphanAllAreas), each
// with the controller it is on. The next draw on that controller finds its
// own again, by address on the controller's live list, and marks it ours
// again: a long fight with many saves keeps one area per helper, not one
// more per save. The pointers are only compared until found on that list;
// forgotten at a load. Game thread.
struct Orphan
{
    RE::ActorHandle actor;
    const RE::CombatController *controller{nullptr};
    const void *area{nullptr};
};
std::vector<Orphan> g_orphans;

void ReadOnce()
{
    g_state = State::Off;
    if (REL::Module::IsVR())
    {
        log::info("combat areas: not on VR; a follower helps only someone they already stand by");
        return;
    }
    // Of SE only 1.5.97 was read (game/Addresses.h): on an older one nothing
    // is made, rather than made by guess.
    if (!REL::Module::IsAE() && !ReadHere())
    {
        log::info("combat areas: not read on this version of the game; a follower helps only someone they already "
                  "stand by");
        return;
    }
    g_referenceVtable = REL::Relocation<std::uintptr_t>{RE::VTABLE_CombatAreaReference[0]}.address();
    g_standardVtable = REL::Relocation<std::uintptr_t>{RE::VTABLE_CombatAreaStandard[0]}.address();
    if (!g_referenceVtable || !g_standardVtable)
    {
        log::warn("combat areas: vtables not found; a follower helps only someone they already stand by");
        return;
    }
    g_state = State::Ready;
    log::info("combat areas: ready (built and added by the engine's own calls); a follower runs to whom they help");
}

// Before the first area is made, the controller's own default area must be
// where the layout puts things: its controller at +10, a small priority at
// +28. Asked again on a controller that has no default area yet.
bool LayoutConfirmed(RE::CombatController *controller)
{
    if (g_layoutConfirmed)
        return true;
    for (auto *entry : controller->GetRuntimeData().areas)
    {
        const auto *area = reinterpret_cast<const Area *>(entry);
        if (!area || reinterpret_cast<std::uintptr_t>(area->vtable) != g_standardVtable)
            continue;
        if (area->controller == controller && area->priority >= 0 && area->priority <= 8)
        {
            g_layoutConfirmed = true;
            log::info("combat areas: layout confirmed against a default area (priority {})", area->priority);
            return true;
        }
        g_state = State::Off;
        log::warn("combat areas: the default area is not laid out as read; a follower helps only someone they "
                  "already stand by");
        return false;
    }
    return false;
}

Area *OursOn(RE::CombatController *controller)
{
    for (auto *entry : controller->GetRuntimeData().areas)
    {
        auto *area = reinterpret_cast<Area *>(entry);
        if (area && reinterpret_cast<std::uintptr_t>(area->vtable) == g_referenceVtable && area->owner == &g_ours)
            return area;
    }
    return nullptr;
}

// The area of ours a save unmarked on this controller, marked ours again;
// null when there is none, or it is no longer on the controller's list.
Area *TakeBackOrphan(RE::CombatController *controller)
{
    const auto known = std::ranges::find(g_orphans, controller, &Orphan::controller);
    if (known == g_orphans.end())
        return nullptr;
    const void *wanted = known->area;
    g_orphans.erase(known);
    for (auto *entry : controller->GetRuntimeData().areas)
    {
        auto *area = reinterpret_cast<Area *>(entry);
        // At the address remembered, and still as the save left it: a
        // reference area of this controller, ours by its priority, with
        // no owner, off.
        if (area && area == wanted && reinterpret_cast<std::uintptr_t>(area->vtable) == g_referenceVtable &&
            area->controller == controller && area->owner == nullptr && area->priority == kPriority &&
            !area->enabled)
        {
            area->owner = &g_ours;
            return area;
        }
    }
    return nullptr;
}

// The worldspace outdoors, the cell indoors.
void *SpaceOf(RE::TESObjectREFR *ref)
{
    auto *cell = ref->GetParentCell();
    if (!cell)
        return nullptr;
    if (cell->IsInteriorCell())
        return cell;
    auto *world = cell->GetRuntimeData().worldSpace;
    return world ? static_cast<void *>(world) : static_cast<void *>(cell);
}

void Aim(Area &area, RE::TESObjectREFR *centre, float radius)
{
    const auto handle = centre->GetHandle().native_handle();
    if (area.reference != handle)
    {
        area.reference = handle;
        area.centre = centre->GetPosition();
        area.space = SpaceOf(centre);
        area.updatedAt = 0.0f; // stale on purpose: the next update re-centres it
    }
    area.priority = kPriority;
    area.radius = radius;
    area.enabled = true;
}

// Built by the engine's own constructor (44462 on AE, 43261 on SE: this, the
// controller, the reference it follows, the radius), which counts it into
// the engine's total of live NiRefObjects, reads the centre and the space
// off the reference and leaves it valid, enabled, at the default priority
// 1; then marked ours and raised over a Hold Position. Onto the
// controller's list as the engine adds a Hold Position area (33259 calls
// 33280; on SE 32510 calls 32526, which wants the list, not the
// controller): a plain append and one reference taken. That list holds the
// one reference to it and frees it with itself: the destructor gives the
// memory back to the engine's heap, where RE::malloc took it.
Area *Make(RE::CombatController *controller, RE::TESObjectREFR *centre, float radius)
{
    auto *area = static_cast<Area *>(RE::malloc(sizeof(Area)));
    if (!area)
        return nullptr;
    using Construct = Area *(Area *, RE::CombatController *, RE::TESObjectREFR *, float);
    static REL::Relocation<Construct *> construct{addr::kCombatAreaReferenceCtor};
    construct(area, controller, centre, radius);
    area->owner = &g_ours;
    area->priority = kPriority;
    using AddArea = void(void *, Area *);
    static REL::Relocation<AddArea *> add{addr::kAddCombatArea};
    add(REL::Module::IsSE() ? static_cast<void *>(&controller->GetRuntimeData().areas) : controller, area);
    return area;
}

RE::CombatController *ControllerOf(RE::Actor *actor)
{
    return actor ? actor->GetActorRuntimeData().combatController : nullptr;
}

// One look at `actor`'s area of ours, just aimed (stability-14): the log is
// told when the engine gives it up, and it is put back (core/Rearm.h).
void LookAt(RE::Actor *actor, RE::CombatController *controller, Area &area, RE::TESObjectREFR *centre,
            bool runStart)
{
    const std::uint32_t id = actor->GetFormID();
    auto looked = std::ranges::find(g_looked, id, &Looked::id);
    if (looked == g_looked.end())
    {
        looked = g_looked.insert(g_looked.end(), Looked{id});
        runStart = true;
    }
    if (looked->controller != controller)
    {
        if (looked->controller)
            log::info("area: {} is in a new fight of the engine's (another combat controller)", NameAndId(actor));
        looked->controller = controller;
        runStart = true;
    }
    const float distance = actor->GetPosition().GetDistance(centre->GetPosition());
    auto *centreActor = centre->As<RE::Actor>();
    const std::string toWhom = centreActor ? NameAndId(centreActor) : fmt::format("{:08X}", centre->GetFormID());
    const RearmStep step = StepRearm(looked->rearm, RearmSeen{runStart, area.valid, ReadPlayTime().seconds, distance});
    if (step.dropped)
        log::info("area: {}'s pull toward {} GIVEN UP by the game as out of reach ({:.0f} away){}", NameAndId(actor),
                  toWhom, distance, step.gaveUp ? "" : " -- to be put back");
    if (step.gaveUp)
        log::info("area: {}'s pull left off for this run (no nearer since it was put back, or put back {} times)",
                  NameAndId(actor), looked->rearm.timedRearms);
    if (step.rearm)
    {
        area.valid = true;
        area.updatedAt = 0.0f; // the next update re-centres it
        log::info("area: {}'s pull toward {} put back ({:.0f} away; {})", NameAndId(actor), toWhom, distance,
                  runStart ? "at the start of the run" : fmt::format("{} this run", looked->rearm.timedRearms));
    }
}

} // namespace

bool CombatAreasAvailable()
{
    std::call_once(g_read, ReadOnce);
    return g_state == State::Ready;
}

bool DrawInCombat(RE::Actor *actor, RE::TESObjectREFR *centre, float radius)
{
    if (!CombatAreasAvailable() || !centre || radius <= 0.0f)
        return false;
    auto *controller = ControllerOf(actor);
    if (!controller)
        return false;
    if (auto *area = OursOn(controller))
    {
        const bool wasOn = area->enabled;
        Aim(*area, centre, radius);
        LookAt(actor, controller, *area, centre, !wasOn);
        return true;
    }
    if (!LayoutConfirmed(controller))
        return false;
    // The one a save unmarked, if it is still there; else a new one.
    auto *made = TakeBackOrphan(controller);
    const bool takenBack = made != nullptr;
    if (takenBack)
        Aim(*made, centre, radius);
    else
        made = Make(controller, centre, radius);
    if (!made)
        return false;
    LookAt(actor, controller, *made, centre, true);
    if (const RE::ActorHandle handle = actor->GetHandle(); std::ranges::find(g_drawn, handle) == g_drawn.end())
        g_drawn.push_back(handle);
    auto *centreActor = centre->As<RE::Actor>();
    log::debug("{} drawn within {:.0f} of {}{}", NameAndId(actor), radius,
               centreActor ? NameAndId(centreActor) : fmt::format("{:08X}", centre->GetFormID()),
               takenBack ? " (the area a save unmarked, taken up again)" : "");
    return true;
}

void ReleaseDraw(RE::Actor *actor)
{
    if (g_state != State::Ready)
        return;
    auto *controller = ControllerOf(actor);
    if (!controller)
        return;
    if (auto *area = OursOn(controller); area && area->enabled)
    {
        area->enabled = false;
        log::debug("{} let go", NameAndId(actor));
    }
}

void OrphanAllAreas()
{
    // Those of an earlier save whose fight is over: the controller took its
    // areas with it.
    std::erase_if(g_orphans, [](const Orphan &orphan) {
        const auto actor = orphan.actor.get();
        return ControllerOf(actor.get()) != orphan.controller;
    });
    int orphaned = 0;
    if (g_state == State::Ready)
        for (const RE::ActorHandle &handle : g_drawn)
        {
            const auto actor = handle.get();
            auto *controller = ControllerOf(actor.get());
            if (!controller)
                continue; // out of the fight: the controller took its areas with it
            // Each of ours on this controller: one is the rule -- one
            // orphaned by an earlier save is taken up again by the next
            // draw (TakeBackOrphan), not left beside a new one.
            if (auto *area = OursOn(controller))
            {
                area->enabled = false;
                area->owner = nullptr;
                ++orphaned;
                std::erase_if(g_orphans, [controller](const Orphan &o) { return o.controller == controller; });
                g_orphans.push_back({handle, controller, area});
            }
        }
    if (orphaned != 0)
        log::debug("combat areas: {} switched off and unmarked", orphaned);
    g_drawn.clear();
    g_looked.clear();
}

void ForgetAreas()
{
    g_drawn.clear();
    g_looked.clear();
    g_orphans.clear();
}

} // namespace fhu::game
