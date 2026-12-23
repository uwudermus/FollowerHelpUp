#include "game/FoeTurn.h"

#include "game/Log.h"
#include "game/Party.h"
#include "game/RunMode.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string>

namespace fhu::game
{
namespace
{

constexpr std::uint32_t kNoAIAcquire = RE::Actor::RecordFlags::kNoAIAcquire;

struct Kept
{
    std::uint32_t id{0};
    RE::ActorHandle actor;
    bool flagOurs{false}; // not there before us: taken off again
    RE::NiPoint3 at; // where they fell
};
std::vector<Kept> g_kept;

float Aside(const RE::NiPoint3 &a, const RE::NiPoint3 &b)
{
    const float x = a.x - b.x;
    const float y = a.y - b.y;
    return std::sqrt(x * x + y * y);
}

void LetGo(const Kept &kept, const char *why)
{
    const auto actor = kept.actor.get();
    if (!actor)
        return;
    if (kept.flagOurs)
        actor->formFlags &= ~kNoAIAcquire;
    log::debug("fallen: {} let go ({}) -- {:.0f} from where they fell", NameAndId(actor.get()), why,
               Aside(actor->GetPosition(), kept.at));
}

// The standard selector's own fields (1.6.1170, read 2026-12-05 and again
// 2026-12-16; vtable 212096, its pick asked at slot 6, 47191; the same on
// 1.5.97, 45918, 2026-12-21).
constexpr std::ptrdiff_t kOwner = 0x10;    // its combat controller
constexpr std::ptrdiff_t kPick = 0x18;     // the handle it keeps
constexpr std::ptrdiff_t kFlags = 0x20;    // bit 0 on, bit 1 passed over
constexpr std::ptrdiff_t kPickedAt = 0x28; // the AI clock at the pick
constexpr std::ptrdiff_t kKeepFor = 0x2C;  // seconds the pick is kept
constexpr std::uint32_t kOn = 0x1u;
constexpr std::uint32_t kPassedOver = 0x2u;
// A little longer than a look; after it whom they fight is theirs again.
constexpr float kKeepSeconds = 1.25f;

template <class T> T Read(const void *base, std::ptrdiff_t at)
{
    T value{};
    std::memcpy(&value, static_cast<const std::byte *>(base) + at, sizeof(T));
    return value;
}

template <class T> void Write(void *base, std::ptrdiff_t at, T value)
{
    std::memcpy(static_cast<std::byte *>(base) + at, &value, sizeof(T));
}

// The selector the controller asks first, if it is the engine's standard one
// and its own; else null.
void *AskedFirst(RE::CombatController *controller)
{
    static const std::uintptr_t standard =
        REL::Relocation<std::uintptr_t>{RE::VTABLE_CombatTargetSelectorStandard[0]}.address();
    for (auto *one : controller->GetRuntimeData().targetSelectors)
    {
        if (!one)
            continue;
        const auto flags = Read<std::uint32_t>(one, kFlags);
        if ((flags & kOn) == 0 || (flags & kPassedOver) != 0)
            continue;
        const bool ours = Read<std::uintptr_t>(one, 0) == standard &&
                          Read<std::uintptr_t>(one, kOwner) == reinterpret_cast<std::uintptr_t>(controller);
        return ours ? one : nullptr;
    }
    return nullptr;
}

bool OnTheirFeet(RE::Actor *actor)
{
    const auto *state = actor ? actor->AsActorState() : nullptr;
    return state && !actor->IsDead() && actor->Is3DLoaded() && !actor->IsDisabled() && !state->IsBleedingOut();
}

RE::Actor *Nearer(RE::Actor *from, RE::Actor *a, RE::Actor *b)
{
    if (!a || !b)
        return a ? a : b;
    const auto at = from->GetPosition();
    return at.GetDistance(b->GetPosition()) < at.GetDistance(a->GetPosition()) ? b : a;
}

// The nearest of the player's side their group fights already.
RE::Actor *KnownToGroup(RE::Actor *foe, RE::CombatGroup *group)
{
    if (!group)
        return nullptr;
    std::vector<RE::ActorHandle> handles;
    {
        RE::BSReadLockGuard guard{group->lock};
        for (const RE::CombatTarget &target : group->targets)
            handles.push_back(target.targetHandle);
    }
    RE::Actor *best = nullptr;
    for (const RE::ActorHandle &handle : handles)
    {
        const auto one = handle.get();
        if (one && !one->IsPlayerRef() && OnTheirFeet(one.get()) && OnPlayersSide(one.get()))
            best = Nearer(foe, best, one.get());
    }
    return best;
}

void TurnOne(RE::Actor *foe, RE::CombatController *controller, const std::vector<RE::Actor *> &followers)
{
    const auto target = foe->GetActorRuntimeData().currentCombatTarget.get();
    if (target && !target->IsPlayerRef() && OnTheirFeet(target.get()))
        return; // on somebody who can fight: the engine's choice stands
    const std::string before = target ? NameAndId(target.get()) : std::string{"nobody"};
    if (RE::Actor *pick = KnownToGroup(foe, controller->combatGroup))
    {
        void *selector = AskedFirst(controller);
        if (selector)
        {
            Write<float>(selector, kKeepFor, kKeepSeconds);
            Write<float>(selector, kPickedAt, RE::AITimer::QTimer());
            Write<std::uint32_t>(selector, kPick, pick->GetHandle().native_handle());
        }
        log::debug("turn: {} was on {} -- {} {} ({:.0f} from them)", NameAndId(foe), before,
                  selector ? "turned to" : "no selector of the engine's to turn them to", NameAndId(pick),
                  foe->GetPosition().GetDistance(pick->GetPosition()));
        return;
    }
    // None of the party is in their fight: one is brought into it.
    RE::Actor *pick = nullptr;
    for (RE::Actor *one : followers)
        if (OnTheirFeet(one))
            pick = Nearer(foe, pick, one);
    if (!pick)
        return;
    const bool said = foe->StartCombat(pick);
    log::info("turn: {} was on {} and their group fights nobody on their feet -- sent at {} ({:.0f} from them): the "
              "engine said {}",
              NameAndId(foe), before, NameAndId(pick), foe->GetPosition().GetDistance(pick->GetPosition()), said);
}

} // namespace

void KeepFallen(RE::Actor *fallen)
{
    if (!fallen)
        return;
    auto kept = std::ranges::find(g_kept, fallen->GetFormID(), &Kept::id);
    if (kept == g_kept.end())
    {
        g_kept.push_back({fallen->GetFormID(), fallen->GetHandle()});
        kept = std::prev(g_kept.end());
        kept->at = fallen->GetPosition();
        const auto *state = fallen->AsActorState();
        log::debug("fallen: {} kept from being gone to as a body (life state {}, marked so already {})",
                  NameAndId(fallen), state ? static_cast<int>(state->GetLifeState()) : -1,
                  (fallen->formFlags & kNoAIAcquire) != 0);
    }
    if ((fallen->formFlags & kNoAIAcquire) == 0)
    {
        fallen->formFlags |= kNoAIAcquire;
        kept->flagOurs = true;
    }
}

void LetRaisedGo(const std::vector<RE::Actor *> &stillDown)
{
    std::erase_if(g_kept, [&](const Kept &kept) {
        if (std::ranges::any_of(stillDown, [&](const RE::Actor *a) { return a && a->GetFormID() == kept.id; }))
            return false;
        LetGo(kept, "not down any more");
        return true;
    });
}

void LetFallenGo(const char *why)
{
    for (const Kept &kept : g_kept)
        LetGo(kept, why);
    g_kept.clear();
}

void LetFallenGo(std::uint32_t id, const char *why)
{
    std::erase_if(g_kept, [&](const Kept &kept) {
        if (kept.id != id)
            return false;
        LetGo(kept, why);
        return true;
    });
}

bool KeepingFallen()
{
    return !g_kept.empty();
}

void TurnFoes(RE::PlayerCharacter *player, const std::vector<RE::ActorHandle> &foes,
              const std::vector<RE::Actor *> &followers)
{
    if (!player || !ReadHere())
        return;
    for (const RE::ActorHandle &handle : foes)
    {
        const auto foe = handle.get();
        auto *controller = OnTheirFeet(foe.get()) ? foe->GetActorRuntimeData().combatController : nullptr;
        if (!controller || !foe->IsInCombat())
            continue;
        TurnOne(foe.get(), controller, followers);
    }
}

} // namespace fhu::game
