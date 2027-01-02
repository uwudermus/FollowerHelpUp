#include "game/HelpUpPair.h"
#include "game/PlayerFall.h"

#include "core/FacePoint.h"
#include "core/HelpSide.h"
#include "core/PairEnd.h"
#include "core/PairRefusals.h"
#include "core/PlayClock.h"
#include "game/FallenHold.h"
#include "game/HandLoad.h"
#include "game/Log.h"
#include "game/OwnFall.h"
#include "game/PairCamera.h"
#include "game/Party.h"
#include "game/PlayerPulse.h"
#include "game/State.h"

#include <Windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <random>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fhu::game
{
namespace
{

bool g_there = false;
bool g_wanted = true;
PairRefusals g_refusals; // for the life of the process
PairsFound g_found;

// The first Animation Injector that knows everything FollowerHelpUp.xml says:
// the check on the fallen's graph variable came with it (by its source, read
// 2026-12-19). Only 1.1.7 was played with, so an older one is told of on the
// menu's page and not refused.
const REL::Version kOldestInjector{1, 1, 0, 0};

// Where the mod's files are, from the game's folder. For the page alone:
// packed in an archive of somebody's making they would not be seen here.
constexpr const char *kPairsFile = "Data/SKSE/Plugins/AnimationInjector/FollowerHelpUp/FollowerHelpUp.xml";
constexpr const char *kClipsFolder = "Data/meshes/actors/character/animations/FollowerHelpUp/";
constexpr const char *kClips[] = {"helpup_pull.hkx",          "helpup_heavy.hkx",        "helpup_right.hkx",
                                  "helpup_left.hkx",          "helpup_combat_right.hkx", "helpup_combat_right2.hkx",
                                  "helpup_combat_left.hkx"};

// One event and one pair in FollowerHelpUp.xml for each clip, by
// core/HelpSide.h's sides in their order. All the clips of a side are made
// for the same place and heading: one is picked at random, a long one (3.2 s)
// rather out of a fight, a short one (2.0 to 2.4 s) rather in one.
struct SideClips
{
    std::vector<const char *> events;
    unsigned longs; // the long ones' bits
};
const SideClips kEvents[kHelpSideCount] = {
    {{"FHUP_HelpUpFront", "FHUP_HelpUpFrontHeavy"}, 0b10u},
    {{"FHUP_HelpUpRight", "FHUP_HelpUpRightCombat", "FHUP_HelpUpRightCombat2"}, 0b001u},
    {{"FHUP_HelpUpLeft", "FHUP_HelpUpLeftCombat"}, 0b01u},
};
// The fallen's graph carries this while the pair is for them: the XML lets it
// start with nobody else.
constexpr const char *kTargetVariable = "bFHUP_HelpTarget";

constexpr float kGlideSeconds = 0.25f;
constexpr float kPlayerGlide = 70.0f;      // the player is moved a metre at the most (the user, 2026-12-19)
// The player and the fallen collide in a fight and stand no nearer than 65:
// put on a side mark, 55 from them, the player is pushed out and counts as in
// the air, and Animation Injector refuses (7 of 7, 2026-12-19). It slides the
// rest by itself.
constexpr float kPlayerApart = 68.0f;
constexpr float kLandsWithin = 0.3f;       // waited for at most, once put there
// Where none within the metre will do (a slope), another side up to two off
// (the user, 2026-12-19).
constexpr float kPlayerFarGlide = 140.0f;
constexpr float kSeekSeconds = 2.0f;       // no side in this long: none will play
constexpr float kSeekEvery = 0.25f;
// No answer in this long: refused, and asked once more; and the last time. It
// began 0.02 s after the event in 55 of 56 starts, 0.05 s in one (2026-12-19).
constexpr float kRefusedAfter = 0.25f;
constexpr float kGivenUpAfter = 0.5f;
constexpr float kPlaysAtMost = 8.0f;       // the longest clip is 3.2 s
constexpr float kMaxRise = 7.5f;           // ground higher at the mark than under the fallen: it refuses from 9.6
constexpr float kMaxDrop = 50.0f;
constexpr float kPairRange = 150.0f;       // the XML's
constexpr float kOffMark = 8.0f;           // so far off the mark, put back on it (KeepOnMark)
constexpr float kOffHeading = 8.0f;        // degrees

// When FollowerHelpUp.xml has each pair let go: its clip's length less the
// XML's Exit (none for the short front one: 0.05 s before the end).
float ExitAt(std::string_view event, const REL::Version &game)
{
    const auto at = [&game](float length, float before) {
        return PairExitAt(length, before, game.major(), game.minor());
    };
    if (event == "FHUP_HelpUpFront")
        return at(1.967f, 0.05f);
    return event.find("Combat") != std::string_view::npos ? at(2.367f, 0.25f) : at(3.167f, 0.55f);
}

float Radians(float degrees) { return degrees * std::numbers::pi_v<float> / 180.0f; }

// A heading as the engine keeps it: 0 up to a whole turn.
float Wrapped(float heading)
{
    const float turn = 2.0f * std::numbers::pi_v<float>;
    heading = std::fmod(heading, turn);
    return heading < 0.0f ? heading + turn : heading;
}

Flat FlatOf(RE::Actor *actor)
{
    const RE::NiPoint3 at = actor->GetPosition();
    return {at.x, at.y};
}

float Apart(Flat a, Flat b) { return std::hypot(a.x - b.x, a.y - b.y); }

bool Synced(RE::Actor *actor)
{
    bool synced = false;
    return actor->GetGraphVariableBool("bIsSynced", synced) && synced;
}

bool InAir(RE::Actor *actor)
{
    const auto *controller = actor->GetCharController();
    return controller && controller->context.currentState == RE::hkpCharacterStateType::kInAir;
}

// Knocked over: no pose to pull anyone up from (Death Alternative's ragdoll
// style lays the player down so).
bool Sprawled(RE::Actor *actor)
{
    const auto *state = actor->AsActorState();
    return actor->IsInRagdollState() || (state && state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal);
}

// On their feet already: a mod that speaks the API may say "up" only then, and
// the clip would lay them down to pull them up. By the height of the head
// over their feet, about 120 for one standing; the number is in the log.
constexpr float kUprightHead = 100.0f;
float HeadHeight(RE::Actor *actor)
{
    auto *root = actor->Get3D(false);
    const auto *head = root ? root->GetObjectByName("NPC Head [Head]") : nullptr;
    return head ? (head->world.translate.z - actor->GetPosition().z) / (std::max)(0.1f, actor->GetScale()) : 0.0f;
}

const char *SkeletonOf(RE::Actor *actor)
{
    auto *race = actor->GetRace();
    const char *model = race ? race->behaviorGraphs[0].GetModel() : nullptr;
    return model ? model : "";
}

// Whom Animation Injector would take for the partner of a helper standing at
// `from`: the nearest upright one on the same skeleton within the pair's
// range, the player too. Is that not the fallen, the pair does not start, and
// nobody else is looked at.
RE::Actor *PartnerAt(RE::Actor *helper, const RE::NiPoint3 &from)
{
    RE::Actor *best = nullptr;
    float nearest = kPairRange;
    const auto consider = [&](RE::Actor *actor) {
        if (!actor || actor == helper || !actor->Is3DLoaded() || actor->IsDead() || actor->IsChild() ||
            _stricmp(SkeletonOf(actor), SkeletonOf(helper)) != 0)
            return;
        if (const float away = actor->GetPosition().GetDistance(from); away < nearest)
        {
            nearest = away;
            best = actor;
        }
    };
    if (auto *lists = RE::ProcessLists::GetSingleton())
        for (const RE::ActorHandle &handle : lists->highActorHandles)
        {
            const auto actor = handle.get();
            const auto *state = actor ? actor->AsActorState() : nullptr;
            if (state && !actor->IsInRagdollState() && state->GetKnockState() == RE::KNOCK_STATE_ENUM::kNormal)
                consider(actor.get());
        }
    consider(RE::PlayerCharacter::GetSingleton());
    return best;
}

// ---- the ground and the walls -------------------------------------------------

// What a straight line through the world meets first: walls, floors, the land.
// People are met too, and gone past.
struct Ray
{
    bool hit = false;
    bool people = false;  // somebody was on the line
    bool unknown = false; // people all the way: what is behind them is not known
    float fraction = 1.0f;
};
constexpr int kPastPeople = 64;
constexpr float kPersonStep = 2.0f; // small: one lying is near the floor, which must not be stepped through

Ray CastRay(RE::Actor *by, const RE::NiPoint3 &from, const RE::NiPoint3 &to)
{
    Ray ray;
    auto *cell = by->GetParentCell();
    auto *world = cell ? cell->GetbhkWorld() : nullptr;
    const RE::NiPoint3 way = to - from;
    const float length = way.Length();
    if (!world || length <= 0.0f)
        return ray;
    const float scale = RE::bhkWorld::GetWorldScale();
    const RE::BSReadLockGuard lock(world->worldLock);
    float start = 0.0f;
    for (int i = 0; i < kPastPeople && start < 1.0f; ++i)
    {
        const RE::NiPoint3 at = from + way * start;
        RE::bhkPickData pick;
        pick.rayInput.from = RE::hkVector4(at.x * scale, at.y * scale, at.z * scale, 0.0f);
        pick.rayInput.to = RE::hkVector4(to.x * scale, to.y * scale, to.z * scale, 0.0f);
        pick.rayInput.filterInfo.SetCollisionLayer(RE::COL_LAYER::kLOS);
        world->PickObject(pick);
        if (!pick.rayOutput.HasHit())
            return ray;
        const float fraction = start + (1.0f - start) * pick.rayOutput.hitFraction;
        auto *ref = RE::TESHavokUtilities::FindCollidableRef(*pick.rayOutput.rootCollidable);
        if (ref && ref->As<RE::Actor>())
        {
            ray.people = true;
            start = fraction + kPersonStep / length;
            continue;
        }
        ray.hit = true;
        ray.fraction = fraction;
        return ray;
    }
    ray.unknown = start < 1.0f;
    return ray;
}

constexpr float kChest = 70.0f;
constexpr float kFloorBelow = 150.0f;
constexpr float kNoFloor = -1000.0f;
constexpr float kOnFloorWithin = 40.0f; // a floor this near the fallen's feet is the one they lie on

// The floor's height at a place, against the fallen's feet: kNoFloor for none
// near, level when people are all there is to see.
float FloorAt(RE::Actor *fallen, Flat at)
{
    const float z = fallen->GetPosition().z;
    const Ray ray = CastRay(fallen, {at.x, at.y, z + kChest}, {at.x, at.y, z - kFloorBelow});
    if (ray.unknown || (!ray.hit && ray.people))
        return 0.0f;
    return ray.hit ? kChest - ray.fraction * (kChest + kFloorBelow) : kNoFloor;
}

bool LandAt(Flat at, float nearZ, float &height)
{
    auto *tes = RE::TES::GetSingleton();
    return tes && tes->GetLandHeight(RE::NiPoint3{at.x, at.y, nearZ}, height);
}

// The ground at each mark against the fallen's: by rays if they see the floor
// the fallen lies on, else by the land, else taken as level.
void RisesAtMarks(RE::Actor *fallen, float (&rises)[kHelpSideCount])
{
    const Flat at = FlatOf(fallen);
    const float z = fallen->GetPosition().z;
    const float own = FloorAt(fallen, at);
    const bool rays = std::abs(own) <= kOnFloorWithin;
    float under = 0.0f;
    const bool land = !rays && LandAt(at, z, under) && std::abs(under - z) <= kOnFloorWithin;
    for (int i = 0; i < kHelpSideCount; ++i)
    {
        const Flat mark = SideMark(at, fallen->GetAngleZ(), kHelpSides[i]);
        float height = 0.0f;
        rises[i] = rays ? FloorAt(fallen, mark) - own : land && LandAt(mark, z, height) ? height - under : 0.0f;
    }
}

// ---- the steps ----------------------------------------------------------------

void ToStage(PairRun &run, PairRun::Stage stage)
{
    run.stage = stage;
    run.stageAt = run.clock;
}

// The sides of the fallen looked at for this helper: the ground there, no wall
// on the way or between it and the fallen, nobody nearer to it than the
// fallen. The nearest that will do, and -1 for none. The player is put on one
// within a metre; only if none of those will do, on another one further off.
// With somebody in the way at the side they stand by, the player is put
// nowhere: the key is dim and they go round by themselves (the user,
// 2026-12-19).
struct SideLook
{
    int side = -1;
    bool over = false; // further than the metre: round the fallen
    float rises[kHelpSideCount]{};
    std::string looked; // of each side, for the log
};
SideLook LookForSide(RE::Actor *fallen, RE::Actor *helper, float reach)
{
    const Flat at = FlatOf(fallen);
    const Flat from = FlatOf(helper);
    const RE::NiPoint3 fallenAt = fallen->GetPosition();
    const RE::NiPoint3 helperAt = helper->GetPosition();
    const RE::NiPoint3 up{0.0f, 0.0f, kChest};
    const bool player = helper->IsPlayerRef();
    SideLook look;
    RisesAtMarks(fallen, look.rises);
    unsigned out = 0;
    unsigned beyond = 0; // the player's metre
    const float apart = player ? kPlayerApart : 0.0f;
    float nearest = kPlayerFarGlide;
    bool othersThere = false; // at the side nearest to the player
    for (int i = 0; i < kHelpSideCount; ++i)
    {
        const Flat mark = SideMark(at, fallen->GetAngleZ(), kHelpSides[i]);
        const RE::NiPoint3 place{mark.x, mark.y, fallenAt.z + look.rises[i]};
        const float off = Apart(mark, from);
        const bool over = player && off > kPlayerGlide;
        // The far one is gone to round the fallen: half of the way is looked
        // at by itself.
        const Flat half = RoundThem(at, from, mark, 0.5f);
        const RE::NiPoint3 middle{half.x, half.y, (helperAt.z + place.z) / 2.0f};
        std::string no;
        if (player ? off > kPlayerFarGlide : helperAt.GetDistance(fallenAt) > reach)
            no = "too far";
        else if (look.rises[i] > kMaxRise || look.rises[i] < -kMaxDrop)
            no = "the ground does not fit";
        else if (std::abs(helperAt.z - place.z) > kMaxDrop)
            no = "another height";
        else if (over ? CastRay(fallen, helperAt + up, middle + up).hit || CastRay(fallen, middle + up, place + up).hit
                     : CastRay(fallen, helperAt + up, place + up).hit)
            no = "a wall on the way";
        else if (CastRay(fallen, fallenAt + up, place + up).hit)
            no = "a wall by the fallen";
        // Asked from where they will stand, not from the mark: 13 further
        // out for the player, which let two third persons by (2026-12-19).
        const Flat stand = SideStand(at, fallen->GetAngleZ(), kHelpSides[i], apart);
        RE::Actor *partner = PartnerAt(helper, {stand.x, stand.y, place.z});
        const bool taken = partner && partner != fallen;
        if (no.empty() && partner != fallen)
            no = taken ? fmt::format("{} is nearer", NameAndId(partner)) : std::string{"nobody to see there"};
        if (player && off < nearest)
        {
            nearest = off;
            othersThere = taken;
        }
        if (!no.empty())
            out |= 1u << i;
        if (over)
            beyond |= 1u << i;
        look.looked += fmt::format("{}{} {:.0f} off, ground {:+.1f}, {}", look.looked.empty() ? "" : "; ",
                                   kHelpSides[i].name, off, look.rises[i],
                                   !no.empty() ? no : over ? std::string{"fits, over a metre"} : std::string{"fits"});
    }
    if (othersThere)
        return look;
    constexpr unsigned kAll = (1u << kHelpSideCount) - 1;
    for (const unsigned left : {out | beyond, out})
        if (look.side < 0 && left != kAll)
            look.side = ChooseHelpSide(at, fallen->GetAngleZ(), from, look.rises, left, kMaxRise, kMaxDrop);
    look.over = look.side >= 0 && (beyond & (1u << look.side)) != 0;
    return look;
}

// A side looked for and the glide to it begun; nobody is moved before all is
// looked at. False, and nobody moved, when none will do; `say` writes why.
bool TakeSide(PairRun &run, RE::Actor *fallen, RE::Actor *helper, bool say)
{
    const SideLook look = LookForSide(fallen, helper, run.reach);
    if (look.side >= 0 || say)
        log::info("pair: {} by {}, {}, in combat {}: {}", NameAndId(helper), NameAndId(fallen),
                  look.side < 0 ? std::string{"no side fits"}
                                : fmt::format("put on the {} side{}", kHelpSides[look.side].name,
                                              look.over ? ", over a metre off" : ""),
                  helper->IsInCombat(), look.looked);
    if (look.side < 0)
        return false;
    run.side = look.side;
    run.round = look.over;
    run.there = false;
    run.from = helper->GetPosition();
    run.fromHeading = helper->GetAngleZ();
    run.apart = helper->IsPlayerRef() ? kPlayerApart : 0.0f;
    // Further out than the mark, the ground goes on as it went up to it.
    const float mark = kHelpSides[look.side].distance;
    run.markZ = fallen->GetPosition().z + look.rises[look.side] * (std::max)(run.apart, mark) / mark;
    ToStage(run, PairRun::Stage::Glide);
    return true;
}

// No side to be put on, but the pair can start from where the helper stands:
// it slides them the last bit and turns the fallen by what is missing.
bool FitsFromHere(RE::Actor *fallen, RE::Actor *helper)
{
    const int side = SideByBearing(FlatOf(fallen), fallen->GetAngleZ(), FlatOf(helper));
    const SideMiss miss = MissOf(FlatOf(fallen), fallen->GetAngleZ(), FlatOf(helper), kHelpSides[side]);
    const float rise = RiseAtMark(helper->GetPosition().z - fallen->GetPosition().z,
                                  Apart(FlatOf(helper), FlatOf(fallen)), kHelpSides[side].distance);
    return InReach(miss, 25.0f, 40.0f) && rise <= kMaxRise && rise >= -kMaxDrop &&
           PartnerAt(helper, helper->GetPosition()) == fallen;
}

// The helper on the way to the mark, `t` 0 to 1.
void Place(const PairRun &run, RE::Actor *fallen, RE::Actor *helper, float t)
{
    const HelpSide &side = kHelpSides[run.side];
    const Flat mark = SideStand(FlatOf(fallen), fallen->GetAngleZ(), side, run.apart);
    const float eased = t * t * (3.0f - 2.0f * t);
    const float turn = Radians(TurnDegrees(run.fromHeading, fallen->GetAngleZ() + Radians(side.facing)));
    const Flat from{run.from.x, run.from.y};
    const Flat to = run.round ? RoundThem(FlatOf(fallen), from, mark, eased)
                              : Flat{from.x + (mark.x - from.x) * eased, from.y + (mark.y - from.y) * eased};
    helper->SetPosition(RE::NiPoint3{to.x, to.y, run.from.z + (run.markZ - run.from.z) * eased}, true);
    helper->SetHeading(Wrapped(run.fromHeading + turn * eased));
}

// Put back on the mark once they have left it: the fight goes on while a
// defeat mod is waited for. Not each frame: one just put there counts as in
// the air until they land.
void KeepOnMark(const PairRun &run, RE::Actor *fallen, RE::Actor *helper)
{
    if (!run.there)
        return; // it starts from where they stand
    const HelpSide &side = kHelpSides[run.side];
    const Flat mark = SideStand(FlatOf(fallen), fallen->GetAngleZ(), side, run.apart);
    const float turned = TurnDegrees(helper->GetAngleZ(), fallen->GetAngleZ() + Radians(side.facing));
    if (Apart(FlatOf(helper), mark) > kOffMark || std::abs(turned) > kOffHeading)
        Place(run, fallen, helper, 1.0f);
}

void Ask(PairRun &run, RE::Actor *fallen, RE::Actor *helper, const std::function<void()> &raise)
{
    static std::mt19937 random{std::random_device{}()};
    ++run.tries;
    const bool marked = fallen->SetGraphVariableBool(kTargetVariable, true);
    // By where they really stand, not by the side they were sent to.
    run.side = SideByBearing(FlatOf(fallen), fallen->GetAngleZ(), FlatOf(helper));
    // The first try finds the fallen still down, so a refusal costs nothing.
    // The second raises first, and so does any with the player lying there:
    // their graph refuses it while they lie (9 of 9 in probe 10).
    if (!run.raised && (run.tries > 1 || fallen->IsPlayerRef()))
    {
        raise();
        run.raised = true;
    }
    const SideClips &clips = kEvents[run.side];
    const bool fight = helper->IsInCombat() || fallen->IsInCombat();
    const char *event = clips.events[PickClip(static_cast<int>(clips.events.size()), clips.longs, fight,
                                              std::uniform_real_distribution<float>{0.0f, 1.0f}(random))];
    run.event = event;
    run.letGo = false;
    const bool answered = helper->NotifyAnimationGraph(event);
    const SideMiss miss = MissOf(FlatOf(fallen), fallen->GetAngleZ(), FlatOf(helper), kHelpSides[run.side]);
    log::info("pair: try {}, {} ({}) sent to {}: the graph answered {}; off the mark {:+.0f} deg and {:+.0f} out; {} {}{}",
              run.tries, event, fight ? "a fight" : "no fight", NameAndId(helper), answered, miss.bearing, miss.distance, NameAndId(fallen),
              run.raised ? "raised first" : "still down", marked ? "" : "; NO such graph variable on the fallen");
    ToStage(run, PairRun::Stage::Sent);
}

// The helper in place: the event, or for one a defeat mod has down that mod
// first. All that takes time is done by now, so that nothing but its answer is
// between their getting up and the animation.
void Go(PairRun &run, RE::Actor *fallen, RE::Actor *helper, const std::function<void()> &raise)
{
    if (!AnswersRaise(run.hold) || run.raised)
    {
        Ask(run, fallen, helper, raise);
        return;
    }
    raise();
    run.raised = true;
    ToStage(run, PairRun::Stage::Asked);
}

// The fallen kept as they lay until the pair has them; a player just raised
// has their controls back for a frame or two and may turn in it.
void HoldFallen(const PairRun &run, RE::Actor *fallen)
{
    if (!fallen->IsPlayerRef())
        HoldHeading(fallen, run.heading);
    else if (run.raised && std::abs(TurnDegrees(run.heading, fallen->GetAngleZ())) >= 0.5f)
        fallen->SetHeading(run.heading);
}

PairStep Ended(PairRun &run, PairStep how, const char *why)
{
    log::info("pair: {} ({:.1f} s, {} tries)", why, run.clock, run.tries);
    // One whose raise was asked of a defeat mod: said already if it played.
    if (run.raised)
        if (const auto fallen = run.fallen.get())
            NoteAnimation(fallen->GetFormID(), false, why);
    DropPair(run);
    return how;
}

} // namespace

void InstallPairs()
{
    PairsFound found;
    found.injector = GetModuleHandleW(L"AnimationInjector.dll") != nullptr;
    found.gameFits = PlayerPulseKnown();
    if (found.injector)
    {
        if (const auto *info = SKSE::GetPluginInfo("AnimationInjector"))
        {
            const auto version = REL::Version::unpack(info->version);
            found.version = fmt::format("{}.{}.{}", version.major(), version.minor(), version.patch());
            found.tooOld = version < kOldestInjector;
        }
        const auto look = [&found](const std::string &path) {
            ++found.files;
            std::error_code error;
            if (std::filesystem::exists(path, error))
                return;
            if (found.filesMissing++ == 0)
                found.firstMissing = path;
        };
        look(kPairsFile);
        for (const char *clip : kClips)
            look(std::string{kClipsFolder} + clip);
    }
    const auto lock = LockState();
    g_found = found;
    g_there = found.injector && found.gameFits;
    log::info("pair: {}", g_there ? "Animation Injector is there -- a raise plays its animation, in third person"
                                  : "no Animation Injector (or VR) -- raised without an animation, as before");
    if (found.injector)
        log::info("pair: Animation Injector {}{}; {} of our {} files seen{}",
                  found.version.empty() ? "of a version it did not say" : found.version,
                  found.tooOld ? " -- older than 1.1.0, which the animations need" : "",
                  found.files - found.filesMissing, found.files,
                  found.filesMissing > 0 ? ", the first not seen: " + found.firstMissing : std::string{});
}

PairsFound WhatPairsFound()
{
    PairsFound found = g_found;
    found.givenUp = g_refusals.GivenUp();
    return found;
}

bool PairsOn()
{
    return g_there && g_wanted && !g_refusals.GivenUp();
}

void SetPairsWanted(bool wanted)
{
    g_wanted = wanted;
}

bool InFirstPerson()
{
    const auto *camera = RE::PlayerCamera::GetSingleton();
    return camera && camera->IsInFirstPerson();
}

const char *PlayerTakenUp(RE::Actor *player)
{
    if (player->IsOnMount())
        return "on a mount";
    if (const auto *state = player->AsActorState(); state && state->IsSwimming())
        return "swimming";
    return Synced(player) ? "in another paired animation" : nullptr;
}

const char *WhyNoPair(RE::Actor *fallen, RE::Actor *helper, bool cameraToo)
{
    if (!PairsOn())
        return "animations are off, or Animation Injector is not there";
    if (!fallen || !helper)
        return "one of them is gone";
    const bool player = fallen->IsPlayerRef();
    const Hold hold = HoldOf(fallen);
    // Ultimo Aliento's own fall kneels the player as the engine's does.
    const bool ours = player && PlayerDownByUs() && !PlayerUnconscious();
    if (!ours && !PairSuits(hold, player, player && PlayerDownByOwnFall()))
        return "not a fall it suits";
    if (PartnerSlow(fallen))
        return "the mod that has them down answered too late the last time";
    if (AnswersRaise(hold) && Sprawled(fallen))
        return "the fallen is knocked over, not in the bleedout pose";
    // The animation is stepped from the player's update. Should the mod have
    // stopped it, none is begun: its own clock runs, and finding out takes 1.5 s.
    if (const std::chrono::duration<double> now = std::chrono::steady_clock::now().time_since_epoch();
        AnswersRaise(hold) && !PulseFelt(now.count(), LastPlayerPulse(), PlayerPulseKnown()))
        return "the player is not being updated";
    // One skeleton for both: no dog helps anyone up with these.
    if (_stricmp(SkeletonOf(fallen), SkeletonOf(helper)) != 0)
        return "not the same skeleton";
    return cameraToo && (player || helper->IsPlayerRef()) && InFirstPerson() ? "first person" : nullptr;
}

bool PlayerBySide(RE::Actor *fallen, RE::Actor *player, std::string &why)
{
    why.clear();
    if (std::abs(player->GetPosition().z - fallen->GetPosition().z) > kMaxDrop ||
        std::ranges::none_of(kHelpSides, [&](const HelpSide &side) {
            return Apart(SideMark(FlatOf(fallen), fallen->GetAngleZ(), side), FlatOf(player)) <= kPlayerGlide;
        }))
        return false;
    SideLook look = LookForSide(fallen, player, 0.0f);
    if (look.side < 0)
        why = std::move(look.looked);
    return look.side >= 0;
}

void HoldHeading(RE::Actor *fallen, float heading)
{
    if (fallen && !fallen->IsPlayerRef())
        fallen->SetHeading(heading);
}

PairRun BeginPair(RE::Actor *fallen, RE::Actor *helper, float reach)
{
    PairRun run;
    run.fallen = fallen->GetHandle();
    run.helper = helper->GetHandle();
    run.hold = HoldOf(fallen);
    run.reach = reach;
    run.heading = fallen->GetAngleZ();
    return run;
}

PairStep StepPair(PairRun &run, float seconds, bool helperDown, bool helperKnocked, const std::function<void()> &raise)
{
    const auto fallenPtr = run.fallen.get();
    const auto helperPtr = run.helper.get();
    RE::Actor *fallen = fallenPtr.get();
    RE::Actor *helper = helperPtr.get();
    if (!fallen || !helper || fallen->IsDead() || helper->IsDead() || !fallen->Is3DLoaded() || !helper->Is3DLoaded())
        return Ended(run, PairStep::Lost, "one of them is gone");
    run.clock += (std::min)(seconds, 0.25f);
    const float inStage = run.clock - run.stageAt;

    if (run.stage == PairRun::Stage::Playing)
    {
        if (!Synced(fallen) && !Synced(helper))
            return Ended(run, PairStep::Over, "played to its end");
        if (fallen->IsPlayerRef() || helper->IsPlayerRef())
            TurnPairCamera(seconds);
        // Not one of a version alone: a late one is let go anywhere.
        const auto game = REL::Module::get().version();
        if (!run.letGo && run.event &&
            LetPairGo(inStage, ExitAt(run.event, game), InjectorEndsPairs(game.major(), game.minor())))
        {
            run.letGo = true;
            const std::string exit = PairExitEvent(run.event);
            const bool one = helper->NotifyAnimationGraph(exit);
            const bool other = fallen->NotifyAnimationGraph(exit);
            log::info("pair: {:.2f} s in and not let go by Animation Injector -- {} sent to both (answered {}, {})",
                      inStage, exit, one, other);
        }
        return inStage > kPlaysAtMost ? Ended(run, PairStep::Over, "still on after 8 s, left to itself")
                                      : PairStep::Going;
    }
    if (run.stage != PairRun::Stage::Sent)
    {
        if (!run.raised && HoldOf(fallen) != run.hold)
            return Ended(run, PairStep::Lost, "the fallen stood up before it began");
        if (helperDown)
            return Ended(run, PairStep::Lost, "the helper went down before it began");
    }
    if (!Synced(fallen) && !Synced(helper))
        HoldFallen(run, fallen);
    // A defeat mod has its own clock on them: one look, and raised.
    const bool noTime = AnswersRaise(run.hold);

    switch (run.stage)
    {
    case PairRun::Stage::Seek:
    {
        if ((fallen->IsPlayerRef() || helper->IsPlayerRef()) && InFirstPerson())
            return Ended(run, PairStep::NoPlay, "first person: no animation");
        if (run.clock < run.nextTry)
            break;
        run.nextTry = run.clock + kSeekEvery;
        // The player asked just now, and is told no at once; a follower in
        // a fight has the next moments to come free.
        const bool last = helper->IsPlayerRef() || run.raised || noTime || inStage >= kSeekSeconds;
        if (helperKnocked && noTime)
            return Ended(run, PairStep::NoPlay, "the helper is knocked about");
        if (helperKnocked)
            return inStage >= kSeekSeconds ? Ended(run, PairStep::Lost, "the helper is knocked about") : PairStep::Going;
        if (TakeSide(run, fallen, helper, last))
            break;
        if (last && FitsFromHere(fallen, helper))
            Go(run, fallen, helper, raise);
        else if (last)
            return Ended(run, PairStep::NoPlay, "no side to play it from");
        break;
    }
    case PairRun::Stage::Glide:
    {
        if (helperKnocked && noTime)
            return Ended(run, PairStep::NoPlay, "the helper was knocked about on the way to the mark");
        if (helperKnocked)
        {
            log::info("pair: {} knocked on the way to the mark; looked for again", NameAndId(helper));
            ToStage(run, PairRun::Stage::Seek);
            break;
        }
        if (run.there)
        {
            const bool air = InAir(helper);
            if (air && inStage < kGlideSeconds + kLandsWithin)
                break;
            if (air || inStage > kGlideSeconds + 0.1f)
                log::info("pair: {} {} {:.2f} s after being put there", NameAndId(helper),
                          air ? "still in the air" : "on the ground", inStage - kGlideSeconds);
            Go(run, fallen, helper, raise);
            break;
        }
        const float t = std::clamp(inStage / kGlideSeconds, 0.0f, 1.0f);
        Place(run, fallen, helper, t);
        run.there = t >= 1.0f;
        break;
    }
    case PairRun::Stage::Asked:
    {
        const RaiseAnswer *answer = AnswerFor(fallen->GetFormID());
        switch (answer ? ReadAnswer(*answer) : Answer::Late)
        {
        case Answer::Up:
            if (helperKnocked)
                return Ended(run, PairStep::NoPlay, "the helper was knocked about as the mod had them up");
            if (run.hold == Hold::Partner)
            {
                const float head = HeadHeight(fallen);
                log::debug("pair: {} is said to be up; the head {:.0f} over the feet", NameAndId(fallen), head);
                if (head >= kUprightHead)
                {
                    StoodBeforeAnswer(fallen->GetFormID());
                    return Ended(run, PairStep::NoPlay, "the mod said \"up\" only once they stood");
                }
            }
            // Not kept on the mark any more, the helper may have walked off.
            if (!KeepsOnMark(*answer) && !FitsFromHere(fallen, helper))
                return Ended(run, PairStep::NoPlay, "the helper had walked off before the mod answered");
            Ask(run, fallen, helper, raise);
            break;
        case Answer::Waiting:
            if (!helperKnocked && KeepsOnMark(*answer))
                KeepOnMark(run, fallen, helper);
            break;
        case Answer::Late:
            return Ended(run, PairStep::NoPlay,
                         !answer                  ? "the mod does not have them down any more"
                         : answer->letGoAt < 0.0f ? "the mod did not answer in time"
                                                  : "the mod let go of them but did not say in time that they are up");
        }
        break;
    }
    case PairRun::Stage::Sent:
        if (Synced(fallen) || Synced(helper))
        {
            if (!run.raised)
            {
                raise();
                run.raised = true;
            }
            const RaiseAnswer *answer = noTime ? AnswerFor(fallen->GetFormID()) : nullptr;
            log::info("pair: on, {:.2f} s after the event; {:.0f} apart{}", inStage,
                      Apart(FlatOf(fallen), FlatOf(helper)),
                      answer ? fmt::format("; {:.2f} s after {} was asked, {:.2f} s after it let go of them",
                                           answer->clock, ToString(run.hold), answer->clock - answer->letGoAt)
                             : std::string{});
            NoteAnimation(fallen->GetFormID(), true, "");
            g_refusals.Played();
            EmptyHands(helper);
            EmptyHands(fallen);
            ToStage(run, PairRun::Stage::Playing);
        }
        // Asked once more only with the fallen still down. Raised for the
        // first try, the player has their controls back and is not pulled
        // into it a second time.
        else if (!run.raised && inStage > kRefusedAfter)
        {
            RE::Actor *partner = PartnerAt(helper, helper->GetPosition());
            log::info("pair: refused (AnimationInjector.log says why); the nearest to {} is {}; asked once more",
                      NameAndId(helper), partner ? NameAndId(partner) : "nobody");
            ToStage(run, PairRun::Stage::Seek);
            run.nextTry = 0.0f;
        }
        else if (run.raised && inStage > kGivenUpAfter)
        {
            // A defeat mod's fall says nothing of the rest: not counted, or
            // three of them would take the animation from every fall.
            if (!noTime && g_refusals.Refused())
                log::warn("pair: Animation Injector is there, but {} in a row were refused and none has played -- no "
                          "animation until the game is started again; AnimationInjector.log says why",
                          kRefusalsAllowed);
            return Ended(run, PairStep::NoPlay, run.tries > 1 ? "refused twice" : "refused, and the fallen is up");
        }
        break;
    default:
        break;
    }
    return PairStep::Going;
}

void DropPair(PairRun &run)
{
    if (run.stage == PairRun::Stage::Playing)
        EndPairCamera();
    if (const auto fallen = run.fallen.get())
    {
        fallen->SetGraphVariableBool(kTargetVariable, false);
        FillHands(fallen.get());
    }
    FillHands(run.helper.get().get());
}

} // namespace fhu::game
