// Our own code, first written in our fork of Follower Tactics (branch helpup-prompt).
#include "game/HelpUp.h"

#include "core/Approach.h"
#include "core/Choose.h"
#include "core/Glow.h"
#include "core/HelpUp.h"
#include "game/CombatArea.h"
#include "game/FallenHold.h"
#include "game/Falls.h"
#include "game/PlayerFall.h"
#include "game/FoeTurn.h"
#include "game/Glow.h"
#include "game/HandLoad.h"
#include "game/HelpKey.h"
#include "game/HelpUpPair.h"
#include "game/HelpUpRing.h"
#include "game/Log.h"
#include "game/Outcomes.h"
#include "game/OwnFall.h"
#include "game/Partners.h"
#include "game/Party.h"
#include "game/PlayerDown.h"
#include "game/Settings.h"
#include "game/State.h"
#include "game/PlayTime.h"
#include "game/PlayerHeal.h"
#include "game/RunMode.h"
#include "game/RunOrder.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace fhu::game
{
namespace
{

// The numbers of a help up: the ini's [Balance], taken when a save is loaded
// or a new game begun (ResetHelpUps), and when the menu's Settings page
// changes them (ApplyBalance) -- then only once no help up is under way, so
// that one help up runs on one set of numbers.
HelpUpStyle g_style = HelpUpStyle{}.Clamped();
bool g_balancePending = false;

void TakeBalance()
{
    const Settings &settings = CurrentSettings();
    g_style = StyleOf(settings);
    SetPairsWanted(settings.animations);
    SetHelpUpRingSize(settings.ringSizePercent / 100.0f);
    SetHelpUpRingHold(settings.holdToHelp);
    SetHelpUpRingDock(settings.dockCorner, settings.dockXPercent / 100.0f, settings.dockYPercent / 100.0f,
                      settings.dockSizePercent / 100.0f);
    SetHelpKeys(settings.helpKey, settings.helpButton);
    g_balancePending = false;
    log::info("balance: {:.1f} s by the fallen, raised to {:.0f}% health, costs {:.0f}% stamina, cover {:.0f}%, "
              "lets go under {:.0f}% health, rests {:.1f} s, {}; a follower nobody helps {}; the fallen player waits "
              "{:.0f} s; animations {}",
              g_style.holdSeconds, g_style.raiseHealth * 100.0f, g_style.staminaCost * 100.0f, g_style.shield * 100.0f,
              g_style.bailHealth * 100.0f, g_style.restSeconds,
              settings.raisesPerFight > 0 ? fmt::format("{} time(s) a fight", settings.raisesPerFight)
                                          : std::string{"as often as they fall"},
              settings.stayDown ? "stays down for the fight" : "gets up alone", settings.fallWaitSeconds,
              settings.animations ? "on" : "off");
}



// After the one raised has been out of the fight this long, the fight they
// were raised in is over, and they may be raised once again in the next.
// A blink out of combat (a menu, between targets) is not the end of it.
constexpr double kFightOverAfter = 5.0;

// One unconscious takes longer to bring round.
HelpUpStyle StyleFor(std::uint32_t targetId)
{
    HelpUpStyle style = g_style;
    const bool player = targetId == 0x14;
    if ((player && PlayerDownByUs() && !PlayerUnconscious()) || (InFall(targetId) && !Unconscious(targetId)))
    {
        style.holdSeconds = CurrentSettings().goldHoldSeconds;
        style.maxSeconds = (std::max)(style.maxSeconds, 3.0 * style.holdSeconds);
    }
    if (Unconscious(targetId) || (player && PlayerUnconscious()))
    {
        style.holdSeconds = CurrentSettings().redHoldSeconds;
        style.maxSeconds = (std::max)(style.maxSeconds, 3.0 * style.holdSeconds);
    }
    return style;
}

struct Attempt
{
    RE::ActorHandle helper;
    RE::ActorHandle target;
    std::uint32_t helperId = 0;
    std::uint32_t targetId = 0;
    HelpUpState state;
    float lastDistance = 0.0f;
    // The farthest they were from the fallen while holding: how much room the
    // fight's 180 leaves within the reach (review of rc3, to be read in play).
    float farthest = 0.0f;
    // The helper's health at the last step by the fallen, for what is given
    // back of what they lose there (core's ShieldRefund); negative while
    // there is no such step yet. And how much was given back in all.
    float lastHealth = -1.0f;
    float shielded = 0.0f;
    // How long this helper stood by the fallen: their own share of the ring,
    // which is the fallen's and may have been filled by another before them.
    double ownHeld = 0.0;
    // The gold on each of them while the moment by them adds up (game/Glow.h).
    HoldGlow helperGlow;
    HoldGlow targetGlow;
    // The ring full, the animation of the raise (game/HelpUpPair.h), from the
    // search for a side to the end of the clip: stepped each frame, and the
    // rule's own steps wait meanwhile. `raised`: the fallen was raised in it,
    // and the attempt stays only so that the helper is not sent elsewhere
    // before it has played out.
    std::optional<PairRun> pair;
    bool raised = false;
    float pairClock = -1.0f; // the animation's own clock at the last look
    int pairStalls = 0;      // looks in a row that found it where it was
    // The player by a full ring: the fallen's heading, held so that their
    // sides stay where they are, and how long the player stood at one (only
    // where there is no key to press).
    std::optional<float> heading;
    float stoodFor = 0.0f;
    RE::NiPoint3 stoodAt;
    bool noSideSaid = false; // once, for the log
    // Ended in this tick's step; taken off the list once all have stepped.
    bool over = false;
};

// How many may be on their way to one fallen at once. Two to the player: one
// who cannot get there must not be what the player dies of (the user,
// 2026-12-13), and the second sets out without waiting for the first to fail.
constexpr int kHelpersForPlayer = 2;

// Game thread, all of it; nothing here outlives a load (ResetHelpUps).
std::vector<Attempt> g_attempts;

// A helper fighting on after an attempt given up, and until when.
struct Rest
{
    std::uint32_t helperId = 0;
    double until = 0.0;
};
std::vector<Rest> g_rests;

// Those raised this fight, how often, and since when they have been out of it
// (-1 while in it). Counted with no limit set too: one set in the middle of a
// fight holds for the whole of it.
struct Raised
{
    std::uint32_t targetId = 0;
    int times = 0;
    double outSince = -1.0;
};
std::vector<Raised> g_raised;

// The fallen followers on whom the engine's no-recovery flag is ours (HoldDown).
struct KeptDown
{
    std::uint32_t id = 0;
    RE::ActorHandle handle;
    bool lost = false; // taken off by something else once, for the log
    bool offForSave = false; // a mod has them too: back on once the save is made
};
// Over the list and our writing of the flag: a mod's word lets go of one on
// its own thread (LetKeptGo). Nothing of the game's is called under it.
std::mutex g_keptLock;
std::vector<KeptDown> g_keptDown;
// Let go by a mod's FHU_Take that the looks have not come to yet: not to be
// held again meanwhile. g_keptLock too.
std::vector<std::uint32_t> g_letGo;
// Of them, those who stay down until the fight is over, helper or none (the
// [Balance] StayDown), as the last look had it.
std::vector<std::uint32_t> g_stayDown;
// When the last look saw the fight on, by those still on their feet. A blink
// out of it does not let the fallen up.
double g_foughtAt = -1000.0;
constexpr double kStayDownGrace = 2.0;

// Those raised or healed up and not yet seen on their feet since: nobody
// goes to them meanwhile, limit or none, for kRaiseSettleSeconds at
// most. A defeat mod keeps the player "down" a moment after the raise; with
// no limit a second helper began and the raise was paid twice
// (review of rc1, harness S6). Forgotten the first look they are not down:
// a new fall after that is helped as any (a flat 5 s cost deaths in the
// harness fuzz with followers who die).
constexpr double kRaiseSettleSeconds = 5.0;
struct JustUp
{
    std::uint32_t targetId = 0;
    double at = 0.0;
};
std::vector<JustUp> g_justUp;

void NoteStoodUp(std::uint32_t targetId, double now)
{
    std::erase_if(g_justUp, [targetId](const JustUp &j) { return j.targetId == targetId; });
    g_justUp.push_back({targetId, now});
}

bool JustRaised(std::uint32_t targetId, double now)
{
    return std::ranges::any_of(g_justUp, [&](const JustUp &j) {
        return j.targetId == targetId && now - j.at < kRaiseSettleSeconds;
    });
}

// What the log last said of why nobody helps each of those down, so that it
// is said once per change and not every half second.
struct Unhelped
{
    std::uint32_t targetId = 0;
    std::string why;
};
std::vector<Unhelped> g_unhelped;

// What is kept of each of the fallen while they are down, forgotten when
// they are no longer: when they were first seen down, by the mod's clock
// (nobody runs to them before kHelpDelaySeconds, core/Choose.h); how long
// someone has stood by them in all -- the ring is theirs, and whoever comes
// goes on from it (`heldNext`: what this tick's steps bring it to, taken once
// all have stepped, so that two by them at once add one tick's time and not
// two); and whose attempt for them last came to nothing.
struct DownSince
{
    std::uint32_t id{0};
    double since{0.0};
    double held{0.0};
    double heldNext{0.0};
    std::uint32_t lastFailed{0};
    // Every attempt for them that came to nothing, by whom (core/Choose.h).
    std::vector<std::uint32_t> failures;
};
std::vector<DownSince> g_downSince;

// The fallen the player stands within reach of, and since when, by the mod's
// clock: how long before a follower running to them makes way (core/Choose.h).
struct BesideSince
{
    std::uint32_t id{0};
    double since{0.0};
};
std::vector<BesideSince> g_besideSince;

// The player's fall, as its fight went: the party who were in the fight at
// some look of it, and every foe seen fighting the party at those looks.
// Kept while the player is down, by the own fall or a defeat mod; read for
// who may run to them (core/Choose.h) and for a fight won (core/OwnFall.h).
std::vector<std::uint32_t> g_fallFighters;
// A foe by handle as well as by id: the id of one made for the fight (FF...)
// is free once they are cleaned up, and the game may give it to another
// actor; a handle is never given twice.
struct FallFoe
{
    std::uint32_t id{0};
    RE::ActorHandle handle;
};
std::vector<FallFoe> g_fallFoes;

std::vector<RE::ActorHandle> FallFoeHandles()
{
    std::vector<RE::ActorHandle> handles;
    for (const FallFoe &foe : g_fallFoes)
        handles.push_back(foe.handle);
    return handles;
}

bool FoughtThisFall(std::uint32_t id)
{
    return std::ranges::find(g_fallFighters, id) != g_fallFighters.end();
}

// Whether the party's fight is on, as this look read it (TickHelpUps). A
// follower out of combat who fought in this fall is sent to the fallen
// player only while it is: once it is won, the win stands them up, and a
// raise then would be their one of the fight for nothing.
bool g_fightOn = false;

DownSince *FallOf(std::uint32_t id)
{
    const auto found = std::ranges::find(g_downSince, id, &DownSince::id);
    return found == g_downSince.end() ? nullptr : &*found;
}

// The time of the last look, and the frames' since: what a raise between two
// looks is dated with.
double g_now = 0.0;

struct Stat
{
    float current = 0.0f;
    float max = 0.0f;
};

// Current is the damaged value; the maximum is that less the damage
// modifier, as the HUD's own meter fills.
Stat ReadStat(RE::Actor *actor, RE::ActorValue av)
{
    auto *owner = actor ? actor->AsActorValueOwner() : nullptr;
    if (!owner)
        return {};
    const float current = owner->GetActorValue(av);
    return {current, current - actor->GetActorValueModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, av)};
}

// Down: in the engine's bleedout, or by a defeat mod, whose fallen lie in an
// animation of its own (game/FallenHold.h).
bool BleedingOut(RE::Actor *actor)
{
    // Unconscious by us: down whatever the engine calls it (game/Falls.h),
    // and the player on their knees by our own fall (game/PlayerFall.h).
    if (actor && Unconscious(actor->GetFormID()))
        return true;
    if (actor && actor->IsPlayerRef() && PlayerDownByUs())
        return true;
    return HoldOf(actor) != Hold::None;
}

// Whether a fall of the player's is this mod's to help in. Only with a defeat
// mod we have tested, or one that speaks the API (game/Partners.h): the switch is hidden without one, and an untested mod's
// bleedout (Price of Defeat, say) may refuse the raise. With the own fall
// (game/OwnFall.h) the player always counts: nobody coming means death.
bool HelpsThePlayer()
{
    return CurrentSettings().enabled &&
           ((CurrentDistances().helpPlayer &&
             (AnyDefeatModLoaded() || AnyPartnerMod() || PartnerHolds(RE::PlayerCharacter::GetSingleton()))) ||
            PlayerDownByOwnFall());
}

// The player stands by someone only while they hold their own movement: a
// defeat mod's blackout or scene takes it away (Death Alternative's
// blackout, seen 2026-12-13: the player counted as a helper on a black
// screen).
bool PlayerInControl()
{
    const auto *controls = RE::ControlMap::GetSingleton();
    return !controls || controls->IsMovementControlsEnabled();
}

bool Down(RE::Actor *actor)
{
    return !actor || actor->IsDead() || BleedingOut(actor);
}

// Staggered, knocked down, getting up or ragdolled: not walking and not
// standing by anyone, through no fault of their own.
bool Knocked(RE::Actor *actor)
{
    if (!actor)
        return false;
    if (const auto *state = actor->AsActorState(); state && state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal)
        return true;
    if (actor->IsInRagdollState())
        return true;
    bool staggering = false;
    return actor->GetGraphVariableBool("IsStaggering", staggering) && staggering;
}

float DistanceBetween(RE::Actor *a, RE::Actor *b)
{
    return a && b ? a->GetPosition().GetDistance(b->GetPosition()) : 0.0f;
}

bool IsHelpingUp(std::uint32_t helperId)
{
    return std::ranges::any_of(g_attempts, [helperId](const Attempt &a) { return a.helperId == helperId; });
}

bool BeingHelped(std::uint32_t targetId)
{
    return std::ranges::any_of(g_attempts, [targetId](const Attempt &a) { return a.targetId == targetId; });
}

// A helper has reached them and is at it: not one only on the way. One
// thrown back a step is still at it -- out of reach on their feet they are
// the helper no more within kStraySeconds, and that ends it.
bool HelperBy(std::uint32_t targetId)
{
    return std::ranges::any_of(
        g_attempts, [targetId](const Attempt &a) { return a.targetId == targetId && !a.over && !a.state.walking; });
}

// Somebody is helping them this moment: by them, and their time adding up.
bool HelpedNow(std::uint32_t targetId)
{
    return std::ranges::any_of(g_attempts, [targetId](const Attempt &a) {
        return a.targetId == targetId && !a.over && !a.state.walking && a.state.clear;
    });
}

bool KeyShown();
bool InOurPair(std::uint32_t id);
} // namespace
// A helper's animation has them now (game/PlayerFall.h).
bool InHelpersAnimation(std::uint32_t id)
{
    return InOurPair(id);
}
// A helper with them or running to them: the crawl stops for both.
bool Helping(std::uint32_t id)
{
    return std::ranges::any_of(g_attempts, [id](const Attempt &a) { return a.targetId == id && !a.over; });
}
namespace
{
// The player helps by holding the key (the menu), and can be told which.
bool HoldMode()
{
    return CurrentSettings().holdToHelp && KeyShown();
}

int HelpersOf(std::uint32_t targetId)
{
    return static_cast<int>(
        std::ranges::count_if(g_attempts, [targetId](const Attempt &a) { return a.targetId == targetId && !a.over; }));
}

bool Resting(std::uint32_t helperId, double now)
{
    return std::ranges::any_of(g_rests,
                               [helperId, now](const Rest &r) { return r.helperId == helperId && now < r.until; });
}

void RestUntil(std::uint32_t helperId, double until)
{
    std::erase_if(g_rests, [helperId](const Rest &r) { return r.helperId == helperId; });
    g_rests.push_back({helperId, until});
}

int TimesRaised(std::uint32_t targetId)
{
    const auto found = std::ranges::find(g_raised, targetId, &Raised::targetId);
    return found == g_raised.end() ? 0 : found->times;
}

void CountRaise(std::uint32_t targetId)
{
    auto found = std::ranges::find(g_raised, targetId, &Raised::targetId);
    if (found == g_raised.end())
        found = g_raised.insert(g_raised.end(), {targetId});
    ++found->times;
    found->outSince = -1.0;
}

// As the settings are now: a limit changed in the menu holds at once.
bool RaisedThisFight(std::uint32_t targetId)
{
    return HelpedEnough(TimesRaised(targetId), CurrentSettings().raisesPerFight);
}

// A fallen follower stands up by themself once the engine has healed them
// over its mark, with next to no health -- and with a longer hold set in the
// menu that came before the ring was whole, so the helper's time and the
// raise's health were lost (seen in play 2026-12-13: three of six). From the
// moment a helper sets out to them (the user, 2026-12-22: one put down by a
// light blow was up in a second, and the run was for nothing) the engine's
// recovery is off (the actor's own flag, what a quest's SetNoBleedoutRecovery
// sets), and on again the moment the attempt ends, however it ends -- unless
// they stay down for the fight (KeepDownForTheFight) -- and before every save:
// nothing of it is kept. Not the player (game/OwnFall.h has theirs, a defeat
// mod its own), and not one who carries the flag already: that is someone
// else's, left as it is.
std::string NameOrId(RE::Actor *actor, std::uint32_t id);

// The flag is the fallen's, one for them however many reasons there are for
// it. Every way it is ours is in g_keptDown.
template <class Why>
void HoldDown(RE::Actor *target, const Why &why)
{
    if (!target || target->IsPlayerRef())
        return;
    const std::uint32_t id = target->GetFormID();
    const auto handle = target->GetHandle();
    // Nor one held by a mod that speaks the API: it keeps them down itself.
    if (HoldOf(target) == Hold::Partner)
        return;
    {
        const std::scoped_lock lock(g_keptLock);
        auto &flags = target->GetActorRuntimeData().boolFlags;
        if (std::ranges::find(g_keptDown, id, &KeptDown::id) != g_keptDown.end() ||
            std::ranges::find(g_letGo, id) != g_letGo.end() ||
            flags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery))
            return;
        flags.set(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
        g_keptDown.push_back({id, handle});
    }
    log::info("help: {} is kept down {}", NameAndId(target), why());
}

// Ours off, whatever it was for. By the handle taken as it was set: they may
// have left the party or the loaded world since. True if it was ours.
bool TakeOff(std::uint32_t targetId)
{
    RE::ActorHandle handle;
    {
        const std::scoped_lock lock(g_keptLock);
        const auto kept = std::ranges::find(g_keptDown, targetId, &KeptDown::id);
        if (kept == g_keptDown.end())
            return false;
        handle = kept->handle;
    }
    const auto target = handle.get();
    const std::scoped_lock lock(g_keptLock);
    // Let go by a mod's word in between: what is on them now is its own.
    const auto kept = std::ranges::find(g_keptDown, targetId, &KeptDown::id);
    if (kept == g_keptDown.end())
        return false;
    if (target)
        target->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
    g_keptDown.erase(kept);
    return true;
}

// The same at the end of an attempt, or with no more reason for it. Not while a
// mod has them down: it may count on the flag, until it lets go of them. Before
// a raise it is TakeOff, whoever has them: the raise would take ours for another
// mod's (HeldDownByOther), and a mod asked to stand them up may give the health
// before its word.
bool LetUp(std::uint32_t targetId)
{
    return !ByAMod(HoldOf(RE::TESForm::LookupByID<RE::Actor>(targetId))) && TakeOff(targetId);
}

// A copy, to look at them one by one with no lock held.
std::vector<KeptDown> KeptNow()
{
    const std::scoped_lock lock(g_keptLock);
    return g_keptDown;
}

void KeepDown(const Attempt &attempt, RE::Actor *target, bool keep)
{
    if (keep)
    {
        HoldDown(target, [&attempt] {
            return fmt::format("while {} is {}", NameOrId(attempt.helper.get().get(), attempt.helperId),
                               attempt.state.walking ? "on the way" : "by them");
        });
        return;
    }
    // Somebody else is still helping them, or they stay down for the fight:
    // no moment in between for the engine to stand them up.
    const bool others = std::ranges::any_of(g_attempts, [&](const Attempt &a) {
        return &a != &attempt && a.targetId == attempt.targetId && !a.over && !a.raised;
    });
    if (target && BleedingOut(target) &&
        (others || std::ranges::find(g_stayDown, attempt.targetId) != g_stayDown.end()))
        return;
    LetUp(attempt.targetId);
}

// Each look: whoever of `fallen` stays down until the fight is over is held,
// helper or none (the user, 2026-12-22). Only the engine's own bleedout: a
// defeat mod has rules of its own. The fight as those on their feet have it --
// the fallen's own combat flag must not keep them down by itself.
void KeepDownForTheFight(const std::vector<RE::Actor *> &fallen, bool fighting, double now)
{
    if (fighting)
        g_foughtAt = now;
    g_stayDown.clear();
    if (!CurrentSettings().stayDown || now - g_foughtAt >= kStayDownGrace)
        return;
    for (RE::Actor *one : fallen)
    {
        if (one->IsPlayerRef() || HoldOf(one) != Hold::Engine)
            continue;
        // Healed: let up. With the flag on the engine gives them nothing back
        // by itself, and lying there they have less than 1 (282 of 284 raises
        // in our logs); off, it stands them up at its next restoring.
        if (ReadStat(one, RE::ActorValue::kHealth).current >= 1.0f)
            continue;
        g_stayDown.push_back(one->GetFormID());
        HoldDown(one, [] { return "until they are helped up or the fight is over"; });
    }
}

// Each look, last: nobody carries the flag without a reason for it. They
// stand (a heal does that with the flag on), are dead, gone from the party or
// from the loaded world, taken by another mod, the fight is over, or the menu
// says otherwise now.
void LetUpWhoNeedNotStay()
{
    std::vector<std::pair<std::uint32_t, const char *>> go;
    for (const KeptDown &kept : KeptNow())
    {
        const auto target = kept.handle.get();
        KeptSeen seen;
        seen.gone = !target || target->IsDead();
        seen.hold = HoldOf(target.get());
        seen.helped = std::ranges::any_of(
            g_attempts, [&](const Attempt &a) { return a.targetId == kept.id && !a.over && !a.raised; });
        seen.stays = std::ranges::find(g_stayDown, kept.id) != g_stayDown.end();
        if (!StaysKept(seen))
            go.emplace_back(kept.id, seen.gone || seen.hold == Hold::None
                                         ? "up, dead or gone"
                                         : "healed, or the fight is over, or they are not with the party");
    }
    for (const auto &[id, why] : go)
    {
        // A mod may have said "down" since they were looked at: then the next look tells.
        if (LetUp(id))
            log::info("help: {} is kept down no more: {}", NameOrId(RE::TESForm::LookupByID<RE::Actor>(id), id), why);
    }
}

void LetAllUp()
{
    g_stayDown.clear();
    for (const KeptDown &kept : KeptNow())
        TakeOff(kept.id);
}

// The look of it: one ring over the fallen, filling while anyone holds by
// them (game/HelpUpRing.h). Called at the start of each attempt, each tick
// while it lasts, and at its end, however it ended. The ring is the
// fallen's: it shows the most any attempt for them has come to, and goes
// only when the last of them is over.
void PresentHelpUpBegin(RE::Actor *target)
{
    ShowHelpUpRing(target);
}
void PresentHelpUpProgress(const Attempt &attempt, double now)
{
    const HelpUpStyle style = StyleFor(attempt.targetId);
    float progress = HelpUpProgress(attempt.state, now, style);
    float rate = HelpUpFillRate(attempt.state, style);
    for (const Attempt &other : g_attempts)
        if (&other != &attempt && other.targetId == attempt.targetId && !other.over && !other.raised)
        {
            progress = (std::max)(progress, HelpUpProgress(other.state, now, style));
            rate = (std::max)(rate, HelpUpFillRate(other.state, style));
        }
    UpdateHelpUpRing(attempt.targetId, progress, rate);
}
// `stood`: the fallen is on their feet with the helper by them -- raised, or
// up by themself in the middle of it. The ring closes before it goes, so
// that standing up and a whole ring are seen together. Otherwise it goes
// only if nobody else is helping them. `attempt` is over by now.
void PresentHelpUpEnd(const Attempt &attempt, bool stood)
{
    KeyInHelpUpRing(attempt.targetId, RingKey::None);
    if (stood)
    {
        FinishHelpUpRing(attempt.targetId);
        return;
    }
    const bool others = std::ranges::any_of(g_attempts, [&](const Attempt &a) {
        return &a != &attempt && a.targetId == attempt.targetId && !a.over;
    });
    // The ring of a fall is there with nobody by them too.
    if (!others && !InFall(attempt.targetId))
        HideHelpUpRing(attempt.targetId);
}

// The health at which the engine stands `target` up: the record's own where
// it overrides it, else the game's share of their maximum (core's
// BleedoutThreshold, as 1.6.1170's 26389 has it).
float ThresholdOf(RE::Actor *target)
{
    auto *owner = target->AsActorValueOwner();
    const float permanentHealth = owner ? owner->GetPermanentActorValue(RE::ActorValue::kHealth) : 0.0f;
    const auto *base = target->GetActorBase();
    const bool overridden = base && base->HasBleedoutOverride();
    const float own = base ? static_cast<float>(base->actorData.bleedoutOverride) : 0.0f;
    float share = 0.15f; // Skyrim.esm's fBleedoutDefault, should the setting not be found
    if (auto *settings = RE::GameSettingCollection::GetSingleton())
        if (auto *setting = settings->GetSetting("fBleedoutDefault"))
            share = setting->GetFloat();
    return BleedoutThreshold(overridden, own, share, permanentHealth);
}

struct Paid
{
    float health = 0.0f;
    float stamina = 0.0f;
    // What the raise was worked out from, for the log.
    float healthBefore = 0.0f;
    float healthMax = 0.0f;
    float threshold = 0.0f;
    // Whether they left bleedout. The engine takes them out of it inside
    // the call that restores their health, so this is known at once.
    bool stood = false;
    // Death Alternative's hold on them was taken off first (LiftDaymoylHold).
    bool daymoylLifted = false;
    // Who had them down: the engine stands them up at once, a defeat mod later.
    Hold hold = Hold::None;
    // Another mod's no-recovery flag was taken off for the raise (HeldDownByOther).
    bool otherHold = false;
};

// A follower in bleedout whom another mod keeps there by the actor's
// no-recovery flag: NFF's "Disable Bleedout Recovery", Last Man Standing. With
// it the engine stands nobody up, whatever health is restored (38633, read
// 2026-12-20). Off for the raise and back on after it, as NFF's own revive
// does: the flag stays theirs. Our own is off by now (LetUp). Not the
// player, whose fall belongs to the defeat mod, and not Acheron's defeated,
// whom its rescue stands up.
bool HeldDownByOther(RE::Actor *target)
{
    const auto *state = target->AsActorState();
    return !target->IsPlayerRef() && state && state->IsBleedingOut() && HoldOf(target) != Hold::Acheron &&
           target->GetActorRuntimeData().boolFlags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
}

// Death Alternative - Your Money or Your Life (daymoyl.esm) keeps a follower
// who went down on the ground: it gives them its Incapacitated debuff and,
// every 10 s while the player fights, knocks them down again for as long as
// they have it (daymoyl_FollowerBehaviorEffectScript, read 2026-12-12). Seen
// in play the same day: raised, and down again five seconds later. Its own
// revive spell (daymoyl_RemoveIncapacitatedEffect1) takes the debuff off and
// then restores health; a raise here does the same. Nothing when the mod is
// not loaded.
bool LiftDaymoylHold(RE::Actor *target)
{
    static RE::SpellItem *const debuff = [] {
        auto *data = RE::TESDataHandler::GetSingleton();
        return data ? data->LookupForm<RE::SpellItem>(0x033926, "daymoyl.esm") : nullptr; // daymoyl_IncapacitatedDebuff
    }();
    return debuff && target->HasSpell(debuff) && target->RemoveSpell(debuff);
}

// The raise: their health up to the share (at least over the threshold), by
// the damage modifier a Restore Health potion lands in -- what the engine's
// own bleedout check reads -- and, if they stood, the helper's stamina down
// by the cost. One who does not stand costs the helper nothing.
Paid RaiseUp(RE::Actor *helper, RE::Actor *target)
{
    Paid paid;
    const Stat health = ReadStat(target, RE::ActorValue::kHealth);
    paid.healthBefore = health.current;
    paid.healthMax = health.max;
    paid.threshold = ThresholdOf(target);
    paid.hold = HoldOf(target); // before health changes it
    if (target->IsPlayerRef() && PlayerDownByUs())
    {
        paid.hold = Hold::None;
        paid.health = g_style.raiseHealth * health.max;
        paid.stood = StandPlayerUp(g_style.raiseHealth);
    }
    else
    if (paid.hold == Hold::DeathAlternative || paid.hold == Hold::Partner)
    {
        // The mod that has them down stands them up when it hears it, a moment
        // later, and gives them the health.
        paid.health = g_style.raiseHealth * health.max;
        paid.stood = AskToRaise(paid.hold, target, g_style.raiseHealth);
    }
    else
    {
        paid.health = RaiseAmount(health.current, health.max, paid.threshold, g_style.raiseHealth);
        paid.daymoylLifted = LiftDaymoylHold(target);
        const bool ours = InFall(target->GetFormID());
        LetFallGo(target);
        // The own fall holds the player down; the raise is ours to give.
        if (target->IsPlayerRef())
            ReleaseOwnFallHold(health.current + paid.health);
        paid.otherHold = HeldDownByOther(target);
        auto &flags = target->GetActorRuntimeData().boolFlags;
        if (paid.otherHold)
            flags.reset(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
        if (auto *owner = target->AsActorValueOwner(); owner && paid.health > 0.0f)
            owner->RestoreActorValue(RE::ActorValue::kHealth, paid.health);
        if (paid.otherHold)
            flags.set(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
        // Health alone does not stand Acheron's defeated follower up; its own
        // rescue does, a moment later. The player it stands up on its next
        // frame for the health, if that is over the share set in it (20%), and
        // finds nobody to rescue then (its source 1.12.1, and its log of 2026-12-13).
        if (paid.hold == Hold::Acheron)
            paid.stood = AskToRaise(paid.hold, target, g_style.raiseHealth);
        else if (paid.hold == Hold::ShadowOfSkyrim)
            paid.stood = true; // by itself, half a second later
        else
            paid.stood = ours ? !(target->AsActorState() && target->AsActorState()->IsBleedingOut())
                              : !BleedingOut(target);
        if (ours && paid.stood)
            NoteFallStood(target->GetFormID());
    }
    if (helper && paid.stood)
    {
        const Stat stamina = ReadStat(helper, RE::ActorValue::kStamina);
        paid.stamina = (std::min)(stamina.current, g_style.staminaCost * stamina.max);
        if (auto *owner = helper->AsActorValueOwner(); owner && paid.stamina > 0.0f)
            owner->DamageActorValue(RE::ActorValue::kStamina, paid.stamina);
    }
    return paid;
}

std::string NameOrId(RE::Actor *actor, std::uint32_t id)
{
    return actor ? NameAndId(actor) : fmt::format("{:08X}", id);
}

void Report(const Attempt &attempt, RE::Actor *helper, RE::Actor *target, HelpUpEnd end, double now, const Paid &paid)
{
    std::string what = ToString(end);
    if (end == HelpUpEnd::Raised)
    {
        const std::string numbers = fmt::format("health {:.0f} of {:.0f}, +{:.0f}; stands at {:.0f}", paid.healthBefore,
                                                paid.healthMax, paid.health, paid.threshold);
        what = paid.stood ? fmt::format("raised ({}; -{:.0f} stamina{})", numbers, paid.stamina,
                                        paid.daymoylLifted                    ? "; Death Alternative's hold lifted"
                                        : AnswersRaise(paid.hold)             ? "; asked of the mod that had them down"
                                        : paid.hold == Hold::ShadowOfSkyrim   ? "; Shadow of Skyrim stands them up"
                                                                              : "")
                          : fmt::format("held by them, but they did NOT stand ({}) -- not counted, no stamina taken",
                                        numbers);
        if (paid.otherHold)
            what += "; another mod's no-recovery flag was off for the raise, and is back on";
    }
    // An attempt that got nowhere: how the helper stands, to say why.
    std::string state;
    if (helper && (end == HelpUpEnd::Timeout || end == HelpUpEnd::Unreached || end == HelpUpEnd::Strayed))
    {
        const Stat health = ReadStat(helper, RE::ActorValue::kHealth);
        const Stat stamina = ReadStat(helper, RE::ActorValue::kStamina);
        const auto *combat = helper->GetActorRuntimeData().combatController;
        state = fmt::format("; the helper {:.0f} away, health {:.0f}%, stamina {:.0f}%, in combat {}, fleeing {}",
                            attempt.lastDistance, health.max > 0.0f ? health.current / health.max * 100.0f : 0.0f,
                            stamina.max > 0.0f ? stamina.current / stamina.max * 100.0f : 0.0f, helper->IsInCombat(),
                            combat && combat->state ? (combat->IsFleeing() ? "true" : "false") : "unknown");
    }
    log::info("help: {} -> {}: {} in {:.2f} s, {:.1f} s of it by them; knocked {}, out of reach {}{}{}{}",
              NameOrId(helper, attempt.helperId), NameOrId(target, attempt.targetId), what,
              now - attempt.state.startedAt, attempt.ownHeld, attempt.state.knocks, attempt.state.strays,
              attempt.farthest > 0.0f ? fmt::format("; at most {:.0f} away while by them", attempt.farthest)
                                      : std::string{},
              attempt.shielded > 0.0f ? fmt::format("; {:.0f} health given back to the helper", attempt.shielded)
                                      : std::string{},
              state);
}

void EndPair(Attempt &attempt)
{
    if (attempt.pair)
        DropPair(*attempt.pair);
    attempt.pair.reset();
}

// Another helper raised the one this attempt was for: over, with nothing
// owed and no rest.
void EndAlongside(Attempt &attempt, double now)
{
    const auto helper = attempt.helper.get();
    const auto target = attempt.target.get();
    attempt.over = true;
    EndPair(attempt);
    KeepDown(attempt, target.get(), false);
    KeepHoldGlow(attempt.helperGlow, helper.get(), false, now);
    KeepHoldGlow(attempt.targetGlow, target.get(), false, now);
    if (helper)
        ReleaseDraw(helper.get());
    ReleaseRunnerStyle(helper.get());
    EndRunClear(attempt.helperId);
    EndRun(helper.get(), attempt.helperId, "another raised them", now);
    PresentHelpUpEnd(attempt, !attempt.state.walking);
    Report(attempt, helper.get(), target.get(), HelpUpEnd::AlreadyUp, now, Paid{});
}

// An order has just ended, and the helper is told once to fight again. The
// order took them out of combat, and left to itself the engine had them
// stand two or three seconds before it began their fight anew (seen in play
// 2026-12-18: let go at 15:50:21.5, in combat at 15:50:24). Whom: the
// nearest to them of those who fight the party now. Not the one they fought
// as the order was given: that one is where they ran from, and once the
// player stood the helper ran all the way back there (seen 2026-12-18,
// 16:59, a troll 1184 away). Nobody fights the party: nothing is said, and
// the engine sees to it as before. Said once -- whom they fight after that
// is the engine's to choose.
void SendBackToFight(RE::Actor *helper)
{
    if (!helper || !helper->Is3DLoaded() || Down(helper))
        return;
    if (helper->IsInCombat())
    {
        log::info("order: {} is in combat as the order ends -- nothing more said", NameAndId(helper));
        return;
    }
    const Foes foes = FoesOfParty();
    RE::Actor *foe = nullptr;
    float nearest = 0.0f;
    for (RE::Actor *one : foes.all)
    {
        if (!one || !one->Is3DLoaded())
            continue;
        const float away = DistanceBetween(helper, one);
        if (!foe || away < nearest)
        {
            foe = one;
            nearest = away;
        }
    }
    if (foe)
    {
        const bool said = helper->StartCombat(foe);
        log::info("order: {} sent back into the fight with {} (the nearest of {} who fight the party, {:.0f} away) "
                  "-- the engine said {}, in combat false -> {}",
                  NameAndId(helper), NameAndId(foe), foes.count, nearest, said, helper->IsInCombat());
    }
    else
        log::info("order: {} not sent back into the fight -- nobody fights the party now; left to the engine",
                  NameAndId(helper));
}

// The order ends by the player: they fight while they hold.
void EndOrderByPlayer(RE::Actor *helper, std::uint32_t id)
{
    EndRunOrder(id, "by the player -- back to the fight");
    SendBackToFight(helper);
}

// An order stands while the player is down and the helper is on their way
// to them, or resting after a run given up. By them, it ends: they fight
// while they hold (counted in the fight through the player's own combat). It ends when they help someone else, fall,
// leave, or are neither sent nor resting once the look has chosen. Resting
// within reach of the player, the rest is cut: the hold begins next look.
void SweepRunOrders(RE::PlayerCharacter *player, double now)
{
    const bool playerDown = player && BleedingOut(player);
    for (std::size_t i = RunOrderCount(); i-- > 0;)
    {
        const std::uint32_t id = RunOrderHelperAt(i);
        RE::Actor *helper = RE::TESForm::LookupByID<RE::Actor>(id);
        const char *why = nullptr;
        bool byPlayer = false;
        // Let go while the fight goes on, they are told to fight again, as
        // one who arrived is (seen 2026-12-18: the player raised
        // while Uthgerd was still on the way under it; let go, she stood out
        // of combat).
        bool sendBack = true;
        if (!playerDown)
        {
            why = player && player->IsDead() ? "the player died" : "the player is up";
            sendBack = player && !player->IsDead();
        }
        else if (!helper || !helper->Is3DLoaded() || !InParty(helper))
        {
            why = "gone from the party";
            sendBack = false;
        }
        else if (Down(helper))
        {
            why = "down themself";
            sendBack = false;
        }
        else
        {
            const auto attempt = std::ranges::find_if(g_attempts, [id](const Attempt &a) { return a.helperId == id && !a.over; });
            if (attempt != g_attempts.end())
            {
                if (attempt->targetId != player->GetFormID())
                    why = "helping someone else";
                else if (!attempt->state.walking)
                    byPlayer = true;
            }
            else if (!Resting(id, now))
                why = "not sent again";
            else if (!(DistanceBetween(helper, player) > g_style.reach))
            {
                std::erase_if(g_rests, [id](const Rest &r) { return r.helperId == id; });
                log::info("order: {} is by the player while resting -- the rest is cut", NameAndId(helper));
            }
        }
        if (byPlayer)
            EndOrderByPlayer(helper, id);
        else if (why)
        {
            EndRunOrder(id, why);
            if (sendBack && helper)
                SendBackToFight(helper);
        }
    }
    for (const std::uint32_t id : LookAtRunOrders(now, playerDown))
        if (playerDown)
            SendBackToFight(RE::TESForm::LookupByID<RE::Actor>(id));
    KeepOrderedOutOfCombat();
}

// What an attempt's end comes to: the raise itself where it was one, the
// rest and the count against a helper who failed, the ring, the log.
void Conclude(Attempt &attempt, RE::Actor *helper, RE::Actor *target, HelpUpEnd end, double now, bool failed)
{
    Paid paid;
    DownSince *fall = FallOf(attempt.targetId);
    if (end == HelpUpEnd::Raised && target)
    {
        // The time by them is spent, stood or not: another by them now does
        // not raise them again on its strength.
        if (fall)
            fall->held = fall->heldNext = 0.0;
        for (Attempt &other : g_attempts)
            if (&other != &attempt && other.targetId == attempt.targetId)
            {
                other.state.held = 0.0;
                EmptyRing(other.state);
            }
        const char *noPair = attempt.pair ? nullptr : WhyNoPair(target, helper);
        paid = RaiseUp(helper, target);
        if (!attempt.pair)
            NoteAnimation(attempt.targetId, false,
                          noPair ? noPair : "none was begun, or its wait ran out (the lines before this say)");
        if (paid.stood)
        {
            // The ring closes first: the others' ends below leave a closing
            // ring alone.
            FinishHelpUpRing(attempt.targetId);
            // Raised: anyone else on their way to them, or by them, is done
            // too. A defeat mod keeps the player "down" a moment longer, and
            // the second helper must not raise them once more.
            for (Attempt &other : g_attempts)
                if (&other != &attempt && other.targetId == attempt.targetId && !other.over)
                    EndAlongside(other, now);
            CountRaise(attempt.targetId);
            NoteStoodUp(attempt.targetId, now);
            NoteRose(attempt.targetId, RoseHow::Helper);
            if (helper)
                RE::SendHUDMessage::ShowHUDMessage(
                    fmt::format("{} helps {} up", NameOf(helper), NameOf(target)).c_str());
        }
        else
        {
            // Still down: not counted as one of their raises, and the helper
            // fights on a while before trying again, as after any attempt
            // that came to nothing.
            failed = true;
            EmptyHelpUpRing(attempt.targetId);
        }
    }
    if (failed && g_style.restSeconds > 0.0)
        RestUntil(attempt.helperId, now + g_style.restSeconds);
    // Another goes first next time, whatever the rest is (core/Choose.h).
    if (failed && fall)
    {
        fall->lastFailed = attempt.helperId;
        fall->failures.push_back(attempt.helperId);
    }
    PresentHelpUpEnd(attempt, (end == HelpUpEnd::Raised && paid.stood) ||
                                  (end == HelpUpEnd::AlreadyUp && !attempt.state.walking));
    Report(attempt, helper, target, end, now, paid);
}

// The raise with everything that was held for it let go first: for a raise
// that does not come out of a step (the animation, the player's key).
void RaiseNow(Attempt &attempt, double now)
{
    const auto helper = attempt.helper.get();
    const auto target = attempt.target.get();
    TakeOff(attempt.targetId);
    KeepHoldGlow(attempt.helperGlow, helper.get(), false, now);
    KeepHoldGlow(attempt.targetGlow, target.get(), false, now);
    if (helper)
        ReleaseDraw(helper.get());
    Conclude(attempt, helper.get(), target.get(), HelpUpEnd::Raised, now, false);
}

// Whether somebody is already being helped up with the animation: one pair
// for a fallen at a time.
bool PairedBy(std::uint32_t targetId)
{
    return std::ranges::any_of(
        g_attempts, [targetId](const Attempt &a) { return a.targetId == targetId && a.pair && !a.over; });
}

// Whether they are in an animation of ours just now, on either side of it.
bool InOurPair(std::uint32_t id)
{
    return std::ranges::any_of(
        g_attempts, [id](const Attempt &a) { return (a.helperId == id || a.targetId == id) && a.pair && !a.over; });
}

// Whether the full ring waits for the animation. The player helping is asked
// for the key in first person too, where the raise then has no animation;
// with no key to show, first person waits for nothing. With no ring drawn
// (no SKSE Menu Framework) the player could not tell that it waits, nor for
// what: raised with the full ring, as without Animation Injector (the user,
// 2026-12-19). The same on a horse, in the water or in somebody else's
// paired animation; in one of ours, with another of the fallen, it waits.
bool KeyShown()
{
    return HelpUpRingsDrawn() && !HelpKeyLabel().empty();
}
bool WaitsForPair(RE::Actor *fallen, RE::Actor *helper)
{
    // The clips are for one kneeling.
    if (fallen && (Unconscious(fallen->GetFormID()) || (fallen->IsPlayerRef() && PlayerUnconscious())))
        return false;
    const bool player = helper && helper->IsPlayerRef();
    if (player && (!HelpUpRingsDrawn() || (PlayerTakenUp(helper) && !InOurPair(helper->GetFormID()))))
        return false;
    return PairMayPlay(fallen, helper, /*cameraToo*/ !(player && KeyShown()));
}

// One step of one attempt: true when it is over. Every way out of it lets
// the helper's area go.
bool Step(Attempt &attempt, double now)
{
    const auto helperPtr = attempt.helper.get();
    const auto targetPtr = attempt.target.get();
    RE::Actor *helper = helperPtr.get();
    RE::Actor *target = targetPtr.get();

    // The animation has them: stepped each frame (TickHelpUpFrame). Kept
    // down until it raises them, a save's letting go included.
    if (attempt.pair)
    {
        if (!attempt.raised)
        {
            KeepDown(attempt, target, BleedingOut(target));
            PresentHelpUpProgress(attempt, now);
        }
        attempt.state.lastStepAt = now;
        // Its frames come with the player's update, which a defeat mod may
        // stop while it holds the player down: then it goes nowhere, and the
        // fallen would lie there for good. Raised plainly instead.
        // Two looks in a row: a pause may fall between one look and the next.
        attempt.pairStalls = attempt.pair->clock != attempt.pairClock ? 0 : attempt.pairStalls + 1;
        attempt.pairClock = attempt.pair->clock;
        if (attempt.pairStalls < 2)
            return false;
        log::info("pair: no frame of the player's for two looks -- {}",
                  attempt.raised ? "let go" : "raised without the animation");
        EndPair(attempt);
        if (attempt.raised)
            NoteAnimation(attempt.targetId, false, "no frame of the player's");
        else
            RaiseNow(attempt, now);
        attempt.over = true;
        return true;
    }

    HelpUpSeen seen;
    seen.pairedByAnother = PairedBy(attempt.targetId); // this one has no pair here: stepped above
    seen.fullWaits = WaitsForPair(target, helper) || seen.pairedByAnother;
    // Dismissed on the way counts as gone: they are nobody's helper now. The
    // player whose controls are taken is none either, but for a full ring
    // that waits for them: the key is dim until they have them back.
    const bool waiting = seen.fullWaits && RingFull(attempt.state);
    seen.helperAble = helper && !Down(helper) && helper->Is3DLoaded() &&
                      (InParty(helper) || (helper->IsPlayerRef() && (waiting || PlayerInControl())));
    // By the fallen player, the fight is the player's too: a helper whose
    // order ended on arrival is out of combat until the engine draws them
    // back in, and the hold must not end as a fight over meanwhile. The
    // downed player's own combat may lapse while enemies fight on (they let
    // a downed player go), so whoever fights the party counts too.
    // The same by a fallen follower (harness fuzz, 2026-12-17: a helper
    // dropped out of combat while the foes fought on, and the hold was cut as
    // a fight over).
    // Ultimo Aliento: one of our falls lasts past the fight, and so does
    // the help to them -- the player above all, who no longer stands up by
    // themself when it ends.
    const bool ours = target && (InFall(target->GetFormID()) || (target->IsPlayerRef() && PlayerDownByUs()));
    seen.helperInCombat = helper && (ours || InFight(helper) || helper->IsPlayerRef() ||
                                     (!attempt.state.walking && target &&
                                      (target->IsInCombat() || FoesFightParty())));
    seen.helperKnocked = Knocked(helper);
    // Left 4 Dead: the player's time adds up only while the key is held. Let
    // go, it waits where it is, and so does the time allowed.
    if (helper && helper->IsPlayerRef() && HoldMode() && !HelpKeyHeld())
    {
        seen.helperKnocked = true;
        attempt.state.deadline = (std::max)(attempt.state.deadline, now + g_style.maxSeconds);
    }
    seen.helperLeavesWhenAway = helper && helper->IsPlayerRef();
    seen.targetPresent = target && !target->IsDead() && target->Is3DLoaded();
    seen.targetDown = BleedingOut(target);
    seen.distance = DistanceBetween(helper, target);
    attempt.lastDistance = seen.distance;
    if (!attempt.state.walking)
        attempt.farthest = std::max(attempt.farthest, seen.distance);

    // By the fallen, the helper is covered: a share of what they lost since
    // the last step is given back. Not once out of reach
    // (found reading it, 2026-12-13: one who had stepped away was still
    // covered), and never to one who is down themself -- restoring health is
    // what stands someone up.
    // A follower on the way over does not dodge or block (KeepRunClear):
    // covered on the way too.
    const bool coveredOnTheWay = attempt.state.walking && CoversOnTheWay(helper);
    Stat health = ReadStat(helper, RE::ActorValue::kHealth);
    if (seen.helperAble && attempt.lastHealth >= 0.0f &&
        ((!attempt.state.walking && !(seen.distance > g_style.reach)) || coveredOnTheWay))
    {
        const float back = ShieldRefund(attempt.lastHealth, health.current, g_style.shield);
        if (auto *owner = helper->AsActorValueOwner(); owner && back > 0.0f)
        {
            owner->RestoreActorValue(RE::ActorValue::kHealth, back);
            attempt.shielded += back;
            health = ReadStat(helper, RE::ActorValue::kHealth);
        }
    }
    seen.helperHealthShare = health.max > 0.0f ? health.current / health.max : 1.0f;

    const double heldBefore = attempt.state.held;
    HelpUpEnd end = AdvanceHelpUp(attempt.state, seen, now, StyleFor(attempt.targetId));
    // The ring was full and only the animation was waited for: raised plainly
    // whatever became of the helper (the user, 2026-12-19).
    if (FullRingRaises(attempt.state, seen, end))
    {
        log::info("help: the ring over {} was full as it came to \"{}\" ({}, {:.0f} away) -- raised all the same",
                  NameOrId(target, attempt.targetId), ToString(end), NameOrId(helper, attempt.helperId),
                  seen.distance);
        end = HelpUpEnd::Raised;
    }
    if (end == HelpUpEnd::Raised && helper && helper->IsPlayerRef() && PairsOn())
        if (const char *taken = PlayerTakenUp(helper))
            log::info("help: the player is {} -- raised without the animation", taken);
    attempt.ownHeld += (std::max)(0.0, attempt.state.held - heldBefore);
    attempt.over = end != HelpUpEnd::None;
    // Arrived by the player under an order: the order ends here and they
    // fight again while they hold (asked by the user 2026-12-15: kept out of
    // combat by them, they stood and took the blows until the player stood).
    if (helper && !attempt.state.walking && end == HelpUpEnd::None && UnderRunOrder(helper))
        EndOrderByPlayer(helper, attempt.helperId);
    DownSince *fall = FallOf(attempt.targetId);
    if (fall)
        fall->heldNext = (std::max)(fall->heldNext, attempt.state.held);
    // From the step they arrive on, what they have is what is counted from.
    attempt.lastHealth = attempt.state.walking && !CoversOnTheWay(helper) ? -1.0f : health.current;
    // Gold on both while it adds up; fading on a knock, a step away, or the
    // end. On the fallen for as long as anyone holds by them.
    const bool glowing = end == HelpUpEnd::None && HoldGlows(attempt.state);
    const bool othersHold = std::ranges::any_of(g_attempts, [&](const Attempt &a) {
        return &a != &attempt && a.targetId == attempt.targetId && !a.over && HoldGlows(a.state);
    });
    KeepHoldGlow(attempt.helperGlow, helper, glowing, now);
    KeepHoldGlow(attempt.targetGlow, target, glowing || othersHold, now);
    // On the way or by them: they stay down until the ring is whole. Let go
    // before the raise, which is the engine's to act on, and at any other end.
    if (end == HelpUpEnd::Raised)
        TakeOff(attempt.targetId);
    else
        KeepDown(attempt, target, end == HelpUpEnd::None && seen.targetDown);
    if (end == HelpUpEnd::None)
    {
        // Kept aimed: put back if anything turned it off. Close on the way,
        // room to fight once by them (core HoldRadius).
        if (helper && target)
            DrawInCombat(helper, target, HoldRadius(attempt.state.walking, g_style.reach));
        // On the way to the fallen player the area alone brings them (asked
        // by the user 2026-12-18). The order is kept up only for one
        // already under it: it is given when the run sticks (the stall,
        // core/Approach.h, below at Unreached) or no area could be put on
        // them as the run began (Begin), and to one helper at a time
        // (game/RunOrder.h).
        const bool running = attempt.state.walking && helper && target && !helper->IsPlayerRef();
        const bool toPlayer = running && target->IsPlayerRef();
        if (toPlayer && UnderRunOrder(helper))
            OrderRunToPlayer(helper);
        // To a fallen follower as to the player (the user, 2026-12-20).
        const bool runner = running && RunModeOf(helper) == RunMode::RunnerStyle;
        // Off as they arrive: by the fallen they fight as themselves.
        if (runner && !UnderRunOrder(helper))
            KeepRunnerStyle(helper);
        else
            ReleaseRunnerStyle(helper);
        // Every run, the area alone too: with Fight With Me a helper on the
        // way to a follower dodged and struck instead (3 of 6 arrived, played
        // 2026-12-20). Their combat style is not touched by it.
        if (running)
            KeepRunClear(helper);
        else
            EndRunClear(attempt.helperId);
        if (running)
            NoteRun(helper, seen.distance, now);
        else
            EndRun(helper, attempt.helperId, "arrived", now);
        PresentHelpUpProgress(attempt, now);
        // The ring full: a follower plays it at once. The player is asked for
        // the key (TickHelpUpFrame).
        if (RingFull(attempt.state) && helper && target && !helper->IsPlayerRef() && !PairedBy(attempt.targetId) &&
            WaitsForPair(target, helper))
        {
            attempt.pair = BeginPair(target, helper, g_style.reach);
            attempt.pairClock = -1.0f;
            attempt.pairStalls = 0;
        }
        return false;
    }
    if (helper)
        ReleaseDraw(helper);
    ReleaseRunnerStyle(helper);
    EndRunClear(attempt.helperId);
    EndRun(helper, attempt.helperId, ToString(end), now);
    // Let go too hurt to go on: no order over their rest. It would keep
    // them out of the fight, uncovered, while they get their breath back.
    if (end == HelpUpEnd::HelperHurt && helper && UnderRunOrder(helper))
        EndRunOrder(attempt.helperId, "too hurt to go on");
    // Did not get to the fallen player under the order: it is taken off and
    // not given to them again in this fall. Kept, it held them out of combat
    // run after run while they stood and were beaten, until the player died
    // (seen in play 2026-12-18, 16:54: two helpers 19 s under it, 300 away).
    // They fight again, and the next run is the combat area's, as it was
    // before there were orders.
    // Stuck on the way with no order: one is given (unless refused above, in
    // an earlier run of this fall), and stands through the rest that follows
    // a run given up (game/RunOrder.h), so the rest is spent on the way.
    // Before that, on a game other than 1.6.1170, no order given at a stall
    // (one at a time, or nobody else fights on): they go on under the area at
    // once -- a new run next look, with no rest and not counted as failed.
    bool onUnderArea = false;
    if (end == HelpUpEnd::Unreached && helper && target && target->IsPlayerRef())
    {
        if (UnderRunOrder(helper))
        {
            RefuseRunOrderThisFall(attempt.helperId, "did not get to the player under it");
            log::info("order: {} gets no order again until the player is up -- back to the fight, the combat area "
                      "draws them over",
                      NameAndId(helper));
            SendBackToFight(helper);
        }
        else
        {
            // The runner style has no order to fall back on (the user,
            // 2026-12-20: the order only beside mods like Fight With Me). It
            // counts as failed, so another goes first; it began again at once
            // with nothing changed until then (review, 2026-12-20).
            const bool runner = RunModeOf(helper) == RunMode::RunnerStyle;
            // The fallback the user asked for: stuck this long under the area
            // alone (standing, or walking into bodies).
            const bool given = !runner && OrderRunToPlayer(helper);
            onUnderArea = !given && !runner;
            log::info("order: {} not getting to the player under the area alone ({:.0f} away; no {:.0f} closer in "
                      "{:.0f} s, or out of time) -- {}",
                      NameAndId(helper), seen.distance, kStallProgress, kStallSeconds,
                      given    ? "the order as the fallback"
                      : runner ? "counted as failed, another goes first"
                               : "the fallback NOT given -- on under the area, no rest");
        }
    }
    Conclude(attempt, helper, target, end, now, RestsAfter(end) && !onUnderArea);
    return true;
}

// An attempt begun: `helper` to `target`, `distance` apart. Held by them
// while the moment lasts, and drawn over to them first from further than
// the reach: the same area, centred on them and following them. Without an
// area a help up within reach goes on all the same -- only a step too far
// restarts the moment -- but a run has no way over, and is not begun: the
// helper fights on for a rest's while rather than being asked every tick.
// True when the attempt stands. `counted`: a refusal rests the helper and
// counts against them for this fallen; not for a follower being called off,
// who goes on with the help they are at.
bool Begin(RE::Actor *helper, RE::Actor *target, float distance, double now, bool counted = true)
{
    Attempt attempt;
    attempt.helper = helper->GetHandle();
    attempt.target = target->GetHandle();
    attempt.helperId = helper->GetFormID();
    attempt.targetId = target->GetFormID();
    attempt.lastDistance = distance;
    DownSince *fall = FallOf(attempt.targetId);
    attempt.state = BeginHelpUp(now, StyleFor(attempt.targetId), distance, /*run*/ true, kApproachMaxSeconds, fall ? fall->held : 0.0);
    // The area first (the user, 2026-12-18). The order is given
    // at once only when no area can be put on them, and kept for one still
    // under it from a run given up (its rest is spent on the way).
    bool drawn = DrawInCombat(helper, target, HoldRadius(attempt.state.walking, g_style.reach));
    const bool running = attempt.state.walking && !helper->IsPlayerRef();
    const bool toPlayer = running && target->IsPlayerRef();
    const RunMode mode = running ? ChooseRunMode(helper) : RunMode::StopCombat;
    // In the fight all the way by the runner style, so into it first if they
    // are out of it (no combat controller, nothing to put the area on).
    if (!drawn && toPlayer && mode == RunMode::RunnerStyle && !helper->IsInCombat())
        if (RE::Actor *foe = FoesOfParty().first)
        {
            const bool said = helper->StartCombat(foe);
            drawn = DrawInCombat(helper, target, HoldRadius(attempt.state.walking, g_style.reach));
            log::info("run: {} was out of the fight -- sent into it with {}: the engine said {}, in combat {}, the "
                      "area {}",
                      NameAndId(helper), NameAndId(foe), said, helper->IsInCombat(), drawn ? "on" : "NOT on");
        }
    // The order at once where another mod holds their style, not after a stall.
    const bool orderAtOnce = mode == RunMode::IgnoreCombat;
    if (drawn && mode == RunMode::RunnerStyle && !UnderRunOrder(helper))
        KeepRunnerStyle(helper);
    if (toPlayer && (orderAtOnce || !drawn || UnderRunOrder(helper)))
    {
        const bool already = UnderRunOrder(helper);
        const bool given = OrderRunToPlayer(helper, !drawn);
        if (!drawn && !already)
            log::info("order: no area could be put on {} -- {}", NameAndId(helper),
                      given ? "the order instead" : "and no order given either");
    }
    // Begun by them already, or a follower on the way: covered from this
    // moment.
    if (!attempt.state.walking || CoversOnTheWay(helper))
        attempt.lastHealth = ReadStat(helper, RE::ActorValue::kHealth).current;
    // An order is a way over of its own, area or not.
    const bool held = drawn || UnderRunOrder(helper);
    if (attempt.state.walking && !held)
    {
        log::debug("help: {} cannot be drawn to {} ({:.0f} away) -- not begun", NameAndId(helper), NameAndId(target),
                   distance);
        if (!counted)
            return false;
        RestUntil(attempt.helperId, now + g_style.restSeconds);
        if (fall)
        {
            fall->lastFailed = attempt.helperId;
            fall->failures.push_back(attempt.helperId);
        }
        return false;
    }
    if (attempt.state.walking)
    {
        log::info("help: {} runs {:.0f} to {} ({:.1f} s allowed)", NameAndId(helper), distance, NameAndId(target),
                  attempt.state.walk.deadline - attempt.state.walk.startedAt);
        if (running)
        {
            // Called off from a run to another: that one ends here.
            EndRun(helper, attempt.helperId, "sent to someone else", now);
            NoteRun(helper, distance, now);
            KeepRunClear(helper);
        }
    }
    else
        log::info("help: {} helps {} up from {:.0f} away{}", NameAndId(helper), NameAndId(target), distance,
                  held || helper->IsPlayerRef() ? "" : " (no area to hold them there)");
    // From this moment, not from the next look: up by themself in between.
    KeepDown(attempt, target, true);
    PresentHelpUpBegin(target);
    // The ring as far as the fallen's time has come already.
    PresentHelpUpProgress(attempt, now);
    g_attempts.push_back(std::move(attempt));
    return true;
}

// The player first (the user, 2026-12-18): the player down and nobody on the
// way to them once the free ones were sent, a follower helping another
// follower is called off and sent to the player (core/Choose.h). The other
// keeps their ring time (DownSince): whoever comes next goes on from it. No
// rest and no failure for the one called off.
void CallOffForThePlayer(double now, const std::vector<RE::Actor *> &down, const std::vector<FallenSeen> &fallen,
                         const std::vector<RE::Actor *> &able, const std::vector<HelperSeen> &helpers)
{
    const auto at = std::ranges::find_if(fallen, [](const FallenSeen &f) { return f.first; });
    if (at == fallen.end())
        return;
    const std::size_t playerIndex = static_cast<std::size_t>(at - fallen.begin());
    RE::Actor *player = down[playerIndex];
    std::vector<BusyHelperSeen> busy;
    for (const Attempt &attempt : g_attempts)
    {
        if (attempt.over || attempt.pair || attempt.targetId == at->id)
            continue;
        const auto seen = std::ranges::find(helpers, attempt.helperId, &HelperSeen::id);
        if (seen == helpers.end())
            continue;
        HelperSeen free = *seen;
        free.busy = false;
        BusyHelperSeen one;
        one.id = attempt.helperId;
        one.distanceToPlayer = playerIndex < free.distanceTo.size() ? free.distanceTo[playerIndex] : 0.0f;
        one.holdLeft = attempt.state.walking ? std::numeric_limits<double>::infinity()
                                             : StyleFor(attempt.targetId).holdSeconds - attempt.state.held;
        one.ifFree = WhyNoHelp(free, playerIndex, at->id, g_style.reach, true);
        busy.push_back(one);
    }
    const ActorId called = CallOffForPlayer(*at, HelpersOf(at->id) > 0, busy);
    if (called == 0)
        return;
    const auto helper = std::ranges::find_if(able, [called](RE::Actor *a) { return a->GetFormID() == called; });
    if (helper == able.end())
        return;
    // Sent first: one who cannot be sent (no area, no order) stays with the
    // follower they help (review of rc3).
    const BusyHelperSeen &one = *std::ranges::find(busy, called, &BusyHelperSeen::id);
    if (!Begin(*helper, player, one.distanceToPlayer, now, /*counted*/ false))
        return;
    // Found after Begin: it adds to g_attempts.
    const ActorId playerId = at->id;
    const auto attempt = std::ranges::find_if(
        g_attempts, [&](const Attempt &a) { return a.helperId == called && a.targetId != playerId && !a.over; });
    if (attempt == g_attempts.end())
        return;
    const auto target = attempt->target.get();
    attempt->over = true;
    KeepDown(*attempt, target.get(), false);
    KeepHoldGlow(attempt->helperGlow, *helper, false, now);
    KeepHoldGlow(attempt->targetGlow, target.get(), false, now);
    // Their one area: off, then on again for the player if it can be (under
    // the order it cannot, and must not stay aimed at the follower left).
    ReleaseDraw(*helper);
    DrawInCombat(*helper, player, HoldRadius(/*walking*/ true, g_style.reach));
    PresentHelpUpEnd(*attempt, false);
    Report(*attempt, *helper, target.get(), HelpUpEnd::CalledAway, now, Paid{});
}

// The fallen followers whose only helper is a follower on the way still.
bool OnlyRunTo(std::uint32_t targetId)
{
    const auto theirs = [targetId](const Attempt &a) { return a.targetId == targetId && !a.over; };
    return std::ranges::any_of(g_attempts, theirs) && std::ranges::none_of(g_attempts, [&](const Attempt &a) {
               return theirs(a) && (!a.state.walking || a.pair || a.helperId == 0x14);
           });
}

// Whom of `down` the player stands by, and since when. Whether one of them
// has a follower running to them and the player has stood there long enough
// to go before that one, could they help (LetThePlayerGoFirst asks that).
bool TimePlayerBeside(double now, const std::vector<RE::Actor *> &down)
{
    auto *player = RE::PlayerCharacter::GetSingleton();
    std::vector<BesideSince> beside;
    bool any = false;
    if (player && !Down(player))
        for (RE::Actor *one : down)
        {
            if (one->IsPlayerRef() || !(DistanceBetween(player, one) <= g_style.reach))
                continue;
            const std::uint32_t id = one->GetFormID();
            const auto before = std::ranges::find(g_besideSince, id, &BesideSince::id);
            beside.push_back({id, before == g_besideSince.end() ? now : before->since});
            any = any || (now - beside.back().since + 1e-9 >= kTakeOverSeconds && OnlyRunTo(id));
        }
    g_besideSince = std::move(beside);
    return any;
}

// The player before a follower still running (the user, 2026-12-22): one
// stuck on the way kept the place, and the player beside the fallen was
// offered nothing. The runner fights on, with no rest and no failure; the
// player gone again (kWalkAwaySeconds), followers run as before.
void LetThePlayerGoFirst(double now, const std::vector<RE::Actor *> &down, const std::vector<RE::Actor *> &able,
                         const std::vector<HelperSeen> &helpers)
{
    const auto at = std::ranges::find_if(able, [](RE::Actor *a) { return a->IsPlayerRef(); });
    if (at == able.end())
        return;
    HelperSeen player = helpers[static_cast<std::size_t>(at - able.begin())];
    player.busy = IsHelpingUp(player.id); // one just begun counts
    std::vector<RunToSeen> runs;
    for (std::size_t i = 0; i < down.size(); ++i)
    {
        const std::uint32_t id = down[i]->GetFormID();
        const auto beside = std::ranges::find(g_besideSince, id, &BesideSince::id);
        if (beside != g_besideSince.end() && OnlyRunTo(id))
            runs.push_back({id, WhyNoHelp(player, i, id, g_style.reach), now - beside->since, player.distanceTo[i]});
    }
    const ActorId fallen = PlayerTakesOver(runs);
    if (fallen == 0)
        return;
    const auto target = std::ranges::find_if(down, [fallen](RE::Actor *a) { return a->GetFormID() == fallen; });
    // The player's first: the fallen is not left without a helper in between.
    if (!Begin(*at, *target, std::ranges::find(runs, fallen, &RunToSeen::fallen)->distance, now, /*counted*/ false))
        return;
    for (Attempt &attempt : g_attempts)
    {
        if (attempt.over || attempt.targetId != fallen || attempt.helperId == player.id)
            continue;
        const auto runner = attempt.helper.get();
        attempt.over = true;
        KeepDown(attempt, *target, false);
        KeepHoldGlow(attempt.helperGlow, runner.get(), false, now);
        if (runner)
            ReleaseDraw(runner.get());
        ReleaseRunnerStyle(runner.get());
        EndRunClear(attempt.helperId);
        EndRun(runner.get(), attempt.helperId, ToString(HelpUpEnd::MadeWay), now);
        Conclude(attempt, runner.get(), *target, HelpUpEnd::MadeWay, now, /*failed*/ false);
    }
}

// Who is down and who could help, as core asks for them, and the pairs it
// answers with begun. Whether anyone of the party is down at all.
bool ChooseAndBegin(double now, const std::vector<RE::Actor *> &followers)
{
    std::vector<RE::Actor *> down;
    std::vector<FallenSeen> fallen;
    // Said once each time the player goes into the engine's own bleedout: why
    // they are or are not counted as down (Shadow of Skyrim, seen 2026-12-12:
    // followers did not come and the log said nothing of the player).
    static bool saidPlayerBleeding = false;
    if (auto *player = RE::PlayerCharacter::GetSingleton())
    {
        // Through the actor's state: on the actor itself it reads the wrong
        // memory on 1.6.629 and later (2026-12-14).
        const auto *state = player->AsActorState();
        const bool engineBleedout = state && state->IsBleedingOut();
        const bool engineBleeding = engineBleedout || ShadowOfSkyrimHolds();
        if (engineBleeding && !saidPlayerBleeding)
            log::debug("player: held down -- engine bleedout {}, Shadow of Skyrim holds {}, followers help you up {}, "
                      "counted as down {}, health {:.0f}",
                      engineBleedout, ShadowOfSkyrimHolds(), CurrentDistances().helpPlayer,
                      BleedingOut(player), ReadStat(player, RE::ActorValue::kHealth).current);
        // Shadow of Skyrim's quest as the player goes down: whether it reads
        // enabled then too (it is asked with IsRunning(), see PlayerDown.h).
        if (engineBleeding && !saidPlayerBleeding)
            if (const std::string sos = ShadowOfSkyrimQuestState(); !sos.empty())
                log::info("player: down -- {}", sos);
        saidPlayerBleeding = engineBleeding;
    }
    std::vector<RE::Actor *> maybeDown = followers;
    if (HelpsThePlayer())
        maybeDown.push_back(RE::PlayerCharacter::GetSingleton());
    for (RE::Actor *actor : maybeDown)
    {
        if (!actor)
            continue;
        if (!BleedingOut(actor) || actor->IsDead() || !actor->Is3DLoaded())
            continue;
        const std::uint32_t id = actor->GetFormID();
        // A mod took this fall (the API's case B): nobody of ours goes.
        if (FallTaken(id))
            continue;
        down.push_back(actor);
        auto seen = std::ranges::find(g_downSince, id, &DownSince::id);
        if (seen == g_downSince.end())
            seen = g_downSince.insert(g_downSince.end(), {id, now});
        FallenSeen one;
        one.id = id;
        one.raisedThisFight = RaisedThisFight(id);
        one.beingHelped = HelpersOf(id) >= (actor->IsPlayerRef() ? kHelpersForPlayer : 1);
        one.first = actor->IsPlayerRef();
        one.downFor = now - seen->since;
        one.lastFailed = seen->lastFailed;
        one.failures = seen->failures;
        // Asked of a mod that has yet to answer: raised, for all we know.
        one.justRaised = JustRaised(id, now) || PartnerAsked(id);
        fallen.push_back(one);
    }
    // With anyone at all on the way: nothing to say of them, and no glow.
    const auto helped = [](const FallenSeen &f) { return BeingHelped(f.id); };
    std::erase_if(g_downSince, [&](const DownSince &d) {
        return std::ranges::find(fallen, d.id, &FallenSeen::id) == fallen.end();
    });
    std::erase_if(g_justUp, [&](const JustUp &j) {
        return std::ranges::find(fallen, j.targetId, &FallenSeen::id) == fallen.end();
    });
    // What was said of someone who is no longer down, or who has a helper
    // now, is forgotten: the next time is said afresh.
    std::erase_if(g_unhelped, [&](const Unhelped &u) {
        const auto still = std::ranges::find(fallen, u.targetId, &FallenSeen::id);
        return still == fallen.end() || helped(*still);
    });
    for (std::size_t i = 0; i < fallen.size(); ++i)
        if (fallen[i].raisedThisFight && !helped(fallen[i]) &&
            std::ranges::find(g_unhelped, fallen[i].id, &Unhelped::targetId) == g_unhelped.end())
        {
            g_unhelped.push_back({fallen[i].id, "once"});
            log::info("help: nobody runs to {}: already helped up {} time(s) this fight, the most there is",
                      NameAndId(down[i]), TimesRaised(fallen[i].id));
        }

    const bool playerMayGoFirst = TimePlayerBeside(now, down);

    // Nobody to help: the usual tick ends here, before anything is read.
    if (!playerMayGoFirst &&
        std::ranges::none_of(fallen,
                             [](const FallenSeen &f) { return !f.raisedThisFight && !f.justRaised && !f.beingHelped; }))
        return !down.empty();

    const float iniDistance = CurrentSettings().defaultRunDistance;
    const bool canRun = CombatAreasAvailable();
    std::vector<RE::Actor *> able;
    std::vector<HelperSeen> helpers;
    std::vector<RE::Actor *> mayHelp = followers;
    if (CurrentDistances().playerHelps && PlayerInControl())
        mayHelp.push_back(RE::PlayerCharacter::GetSingleton());
    for (RE::Actor *actor : mayHelp)
    {
        if (!actor || Down(actor) || !actor->Is3DLoaded())
            continue;
        const std::uint32_t id = actor->GetFormID();
        const Stat stamina = ReadStat(actor, RE::ActorValue::kStamina);
        HelperSeen seen;
        seen.id = id;
        // Ultimo Aliento: the player down by our fall is not stood up by the
        // fight's end, so a follower comes to them in a fight or out of one.
        seen.inCombat = InFight(actor) || PlayerDownByUs();
        // Out of combat, only an order gets them there: without one (another
        // game version, Shadow of Skyrim) they would be begun and let go each look.
        seen.foughtThisFall = g_fightOn && FoughtThisFall(id) && RunOrdersAvailable() && RunOrderOpenTo(id);
        seen.busy = IsHelpingUp(id);
        seen.inRaise = InOurPair(id);
        seen.resting = Resting(id, now);
        seen.stamina = stamina.current;
        seen.staminaCost = g_style.staminaCost * stamina.max;
        const Stat health = ReadStat(actor, RE::ActorValue::kHealth);
        seen.healthShare = health.max > 0.0f ? health.current / health.max : 1.0f;
        seen.minHealthShare = g_style.bailHealth;
        seen.runDistance = CurrentDistances().For(WhoIs(actor).key, iniDistance);
        seen.canRun = canRun;
        if (actor->IsPlayerRef())
        {
            // The player helps whoever they stand by, in a fight or not; nobody draws them anywhere.
            seen.inCombat = true;
            seen.runDistance = g_style.reach;
            seen.canRun = false;
        }
        seen.distanceTo.reserve(down.size());
        for (RE::Actor *one : down)
            seen.distanceTo.push_back(DistanceBetween(actor, one));
        able.push_back(actor);
        helpers.push_back(std::move(seen));
    }

    const std::vector<Pairing> pairs = ChooseHelpers(fallen, helpers, g_style.reach);
    for (const Pairing &pair : pairs)
    {
        const auto helper = std::ranges::find_if(able, [&](RE::Actor *a) { return a->GetFormID() == pair.helper; });
        const auto target = std::ranges::find_if(down, [&](RE::Actor *a) { return a->GetFormID() == pair.fallen; });
        if (helper != able.end() && target != down.end())
            Begin(*helper, *target, pair.distance, now);
    }
    CallOffForThePlayer(now, down, fallen, able, helpers);
    if (playerMayGoFirst)
        LetThePlayerGoFirst(now, down, able, helpers);

    // Whoever is down and has nobody coming: why, for each follower who
    // might have. Said when it changes -- the reasons, not the numbers, which
    // move every tick.
    for (std::size_t i = 0; i < fallen.size(); ++i)
    {
        const FallenSeen &one = fallen[i];
        // Just fallen: nobody is meant to come yet, so nothing to say.
        if (one.raisedThisFight || one.justRaised || helped(one) || one.downFor + 1e-9 < kHelpDelaySeconds)
            continue;
        std::string reasons, said;
        for (std::size_t h = 0; h < helpers.size(); ++h)
        {
            const HelperSeen &helper = helpers[h];
            const NoHelp why = WhyNoHelp(helper, i, one.id, g_style.reach, one.first);
            // Free to help, and sent to someone else who is down.
            const char *words = why == NoHelp::None ? "went to someone else" : ToString(why);
            std::string numbers;
            if (why == NoHelp::Tired)
                numbers = fmt::format(" ({:.0f} of the {:.0f} it costs)", helper.stamina, helper.staminaCost);
            else if (why == NoHelp::TooFar)
                numbers = fmt::format(" ({:.0f} away, runs {:.0f})", helper.distanceTo[i], helper.runDistance);
            else if (why == NoHelp::Hurt)
                numbers = fmt::format(" ({:.0f}% of their health, goes with {:.0f}%)", helper.healthShare * 100.0f,
                                      helper.minHealthShare * 100.0f);
            reasons += fmt::format("{}{:08X}:{}", reasons.empty() ? "" : ";", helper.id, static_cast<int>(why));
            said += fmt::format("{}{} {}{}", said.empty() ? "" : "; ", NameOf(able[h]), words, numbers);
        }
        if (helpers.empty())
            said = "no other follower is on their feet";
        const auto last = std::ranges::find(g_unhelped, one.id, &Unhelped::targetId);
        if (last != g_unhelped.end() && last->why == reasons)
            continue;
        if (last != g_unhelped.end())
            last->why = reasons;
        else
            g_unhelped.push_back({one.id, reasons});
        log::info("help: nobody runs to {}: {}", NameAndId(down[i]), said);
    }
    return true;
}

} // namespace

// While the player is down: what the fight reads as, each time it changes --
// the player's combat, the followers', and who fights the party -- so a stand
// up as won, or a hold ended as a fight over, can be read from the log.
std::string g_fightSaid;

void SayFightWhileDown(RE::PlayerCharacter *player, const std::vector<RE::Actor *> &followers, bool partyFighting)
{
    if (!player || !BleedingOut(player))
    {
        g_fightSaid.clear();
        return;
    }
    const int followersIn = static_cast<int>(
        std::ranges::count_if(followers, [](RE::Actor *a) { return a && a->IsInCombat(); }));
    const Foes foes = FoesOfParty();
    std::string said = fmt::format("{} -- the player in combat {}, followers in combat {}, foes on the party {}{}, "
                                   "orders {}",
                                   partyFighting ? "on" : "over", player->IsInCombat(), followersIn, foes.count,
                                   foes.first ? fmt::format(" (one: {})", NameAndId(foes.first)) : std::string{},
                                   RunOrderCount());
    if (said == g_fightSaid)
        return;
    g_fightSaid = said;
    log::info("fight while the player is down: {}", said);
}

namespace
{

// Each look, and each frame from the player's update (NoteFallFrame): while
// the player is down, who of the party is in the fight and who fights the
// party, added to what this fall has seen; forgotten at the first look once
// they are up. From the frame they fall: struck down by a fight's last blow,
// or let go by the enemies at once, the first look half a second later sees
// nobody in it.
void NoteFallFight(RE::PlayerCharacter *player, const std::vector<RE::Actor *> &followers)
{
    if (!player || !BleedingOut(player))
    {
        g_fallFighters.clear();
        g_fallFoes.clear();
        return;
    }
    for (RE::Actor *a : followers)
        if (a && !Down(a) && InFight(a) && !FoughtThisFall(a->GetFormID()))
            g_fallFighters.push_back(a->GetFormID());
    for (RE::Actor *foe : FoesOfParty().all)
    {
        const auto known = std::ranges::find(g_fallFoes, foe->GetFormID(), &FallFoe::id);
        if (known == g_fallFoes.end())
            g_fallFoes.push_back({foe->GetFormID(), foe->GetHandle()});
        else if (known->handle.get().get() != foe)
            known->handle = foe->GetHandle(); // another actor under a foe's old id: they are the foe now
    }
}

// Of the foes this fall has seen fight the party, how many are alive and
// in the loaded world still. One who ran off far enough to be unloaded is
// out of this fight. None seen, from the frame of the fall on: there was
// nobody left to fight (Last Man Standing counts the same).
int FallFoesLeft()
{
    return static_cast<int>(std::ranges::count_if(g_fallFoes, [](const FallFoe &known) {
        const auto foe = known.handle.get();
        return foe && !foe->IsDead() && foe->Is3DLoaded();
    }));
}

} // namespace

bool TickHelpUps(double now, const std::vector<RE::Actor *> &followers)
{
    g_now = now;
    // Before the takes are read: one let go after this waits for the next look.
    {
        const std::scoped_lock lock(g_keptLock);
        g_letGo.clear();
    }
    // Falls a mod took since the last look (the API's case B): our help lets
    // go of them at once, and nobody goes to them until they are up or dead.
    for (const TakenFall &taken : TakeFollowers())
    {
        const std::string why = fmt::format("taken by \"{}\"", taken.mod);
        std::erase(g_stayDown, taken.id); // the flag went with its word (LetKeptGo)
        EndHelpUpsFor(taken.id, why.c_str());
        LetFallenGo(taken.id, why.c_str());
    }
    // A raise that its mod never answered is not counted.
    for (const std::uint32_t id : StepPartners(now, BeingHelped))
        if (const auto raised = std::ranges::find(g_raised, id, &Raised::targetId); raised != g_raised.end())
            raised->times = (std::max)(0, raised->times - 1);
    if (g_balancePending && g_attempts.empty())
        TakeBalance();
    std::erase_if(g_rests, [now](const Rest &r) { return now >= r.until; });
    std::erase_if(g_justUp, [now](const JustUp &j) { return now - j.at >= kRaiseSettleSeconds; });
    // The raises of a fight: forgotten when the whole party has been out of it a while.
    // Not the one raised alone: Acheron calms whoever it defeats, the player
    // too, and their raise was forgotten mid-fight (seen 2026-12-12).
    // The party's own combat flags do not tell it alone: a helper under a run
    // order is out of combat by our doing, one whose order was let go by the
    // player is out of it a second or two, at times for the rest of the hold
    // (measured 2026-12-16), and enemies leave a downed player be. So whoever
    // fights anyone on the player's side counts too (game/Party.h). The order
    // itself is not counted: that kept the fight going after it was won, and
    // the fallen player died waiting.
    auto *player = RE::PlayerCharacter::GetSingleton();
    const bool partyFighting = (player && player->IsInCombat()) ||
                               std::ranges::any_of(followers, [](RE::Actor *a) { return a && a->IsInCombat(); }) ||
                               FoesFightParty();
    SayFightWhileDown(player, followers, partyFighting);
    const bool isDown = player && BleedingOut(player);
    NoteFallFight(player, followers);
    // A fall of the player's that is not ours is left alone, the enemies too.
    const bool isOurFall = isDown && HelpsThePlayer();
    std::vector<RE::Actor *> fallenNow;
    if (isOurFall)
        fallenNow.push_back(player);
    for (RE::Actor *a : followers)
        if (a && !a->IsDead() && BleedingOut(a) && !FallTaken(a->GetFormID()))
            fallenNow.push_back(a);
    for (RE::Actor *a : fallenNow)
        KeepFallen(a);
    LetRaisedGo(fallenNow);
    KeepDownForTheFight(fallenNow,
                        (player && player->IsInCombat()) || FoesFightParty() ||
                            std::ranges::any_of(followers, [](RE::Actor *a) { return !Down(a) && a->IsInCombat(); }),
                        now);
    if (isOurFall)
        TurnFoes(player, FallFoeHandles(), followers);
    g_fightOn = partyFighting;
    std::erase_if(g_raised, [now, partyFighting](Raised &r) {
        auto *actor = RE::TESForm::LookupByID<RE::Actor>(r.targetId);
        if (!actor || actor->IsDead())
            return true;
        if (partyFighting)
        {
            r.outSince = -1.0;
            return false;
        }
        if (r.outSince < 0.0)
            r.outSince = now;
        return now - r.outSince >= kFightOverAfter;
    });
    // Each attempt goes on from what the fallen's time had come to at the
    // last tick; what the steps make of it is taken once all have stepped.
    for (Attempt &a : g_attempts)
        if (const DownSince *fall = FallOf(a.targetId))
            a.state.held = (std::max)(a.state.held, fall->held);
    for (Attempt &a : g_attempts)
        if (!a.over)
            Step(a, now);
    std::erase_if(g_attempts, [](const Attempt &a) { return a.over; });
    for (DownSince &fall : g_downSince)
        fall.held = fall.heldNext;
    TickGlows(now);
    const bool anyoneDown = ChooseAndBegin(now, followers);
    FallsLook falls;
    falls.now = now;
    falls.partyFighting = partyFighting;
    falls.bleeding = [](RE::Actor *a) { return BleedingOut(a); };
    falls.attended = [](std::uint32_t id) { return HelpedNow(id); };
    falls.raise = [now](RE::Actor *a) {
        const Paid paid = RaiseUp(nullptr, a);
        if (paid.stood)
            NoteStoodUp(a->GetFormID(), now);
        return paid.stood;
    };
    StepFalls(falls, followers);
    StepPlayerFall(now, followers, HelpedNow(0x14));
    // The player's own fall (game/OwnFall.h): its wait, and a fight won
    // while they lay there stands them up as a helper would, unpaid.
    // A follower's healing spell on the player down by the own fall: the
    // spell is the help, whatever it healed (game/PlayerHeal.h). Unpaid in
    // stamina -- the spell cost its magicka -- and not their one raise of
    // the fight.
    if (player && PlayerDownByOwnFall())
        if (const auto heal = TakeHealOnPlayer())
        {
            RE::Actor *healer = RE::TESForm::LookupByID<RE::Actor>(heal->casterId);
            const Paid paid = RaiseUp(nullptr, player);
            log::info("own fall: {}'s {} stands the player up -- health {:.0f} -> {:.0f} (stands at {:.0f}), up {}",
                      healer ? NameAndId(healer) : fmt::format("{:08X}", heal->casterId), heal->effect,
                      paid.healthBefore, paid.healthBefore + paid.health, paid.threshold, paid.stood);
            if (paid.stood)
            {
                FinishHelpUpRing(player->GetFormID());
                NoteStoodUp(player->GetFormID(), now);
                NoteRose(player->GetFormID(), RoseHow::Healed);
                if (healer)
                    RE::SendHUDMessage::ShowHUDMessage(fmt::format("{} heals you up", NameOf(healer)).c_str());
            }
        }
    if (player)
    {
        OwnFallLook look;
        look.helped = HelperBy(player->GetFormID());
        look.onTheWay = BeingHelped(player->GetFormID());
        look.partyFighting = partyFighting;
        // Near the player only: one told to wait far off won nothing (seen
        // 2026-12-13: "followers with the player: none" and yet "standing").
        look.followerStanding = std::ranges::any_of(followers, [player](RE::Actor *a) {
            return a && a->Is3DLoaded() && !Down(a) &&
                   IsNearPlayer(player->GetPosition().GetDistance(a->GetPosition()));
        });
        // Every follower in the fight down too: one in bleedout, and none on
        // their feet who is fighting or near. One told to wait far off and
        // out of combat was not in this fight; one chasing an archer is.
        const bool anyBleeding =
            std::ranges::any_of(followers, [](RE::Actor *a) { return a && a->Is3DLoaded() && BleedingOut(a); });
        const bool anyFighting = std::ranges::any_of(followers, [player](RE::Actor *a) {
            return a && a->Is3DLoaded() && !Down(a) &&
                   (InFight(a) || IsNearPlayer(player->GetPosition().GetDistance(a->GetPosition())));
        });
        look.partyDown = anyBleeding && !anyFighting;
        look.fighterStanding = std::ranges::any_of(followers, [player](RE::Actor *a) {
            return a && a->Is3DLoaded() && !Down(a) && FoughtThisFall(a->GetFormID()) &&
                   IsNearPlayer(player->GetPosition().GetDistance(a->GetPosition()));
        });
        look.foesLeft = FallFoesLeft();
        // Nobody who could come: a helper by them or on the way would be one.
        look.nobodyToCome = !anyFighting && !look.helped && !look.onTheWay;
        look.threshold = ThresholdOf(player);
        look.waitSeconds = CurrentSettings().fallWaitSeconds;
        if (StepOwnFall(now, look) == OwnFallEnd::StandUp)
        {
            const Paid paid = RaiseUp(nullptr, player);
            if (paid.stood)
                NoteRose(player->GetFormID(), RoseHow::Won);
            if (paid.stood)
                log::info("own fall: stood up -- health {:.0f} -> {:.0f} (stands at {:.0f})", paid.healthBefore,
                          paid.healthBefore + paid.health, paid.threshold);
            else
                log::warn("own fall: given {:.0f} health and STILL DOWN (health {:.0f}, stands at {:.0f}); switching "
                          "the own fall off in the menu ends the fall",
                          paid.health, ReadStat(player, RE::ActorValue::kHealth).current, paid.threshold);
        }
    }
    LetUpWhoNeedNotStay();
    SweepRunOrders(player, now);
    // Who fell and who rose, told to the mods of consequences (case B).
    LookOutcomes(player, followers, now);
    // What a mod that speaks the API hears of the help: it may stop its clock.
    TellPartners([](std::uint32_t id) {
        return HelperBy(id) ? HelpState::By : BeingHelped(id) ? HelpState::OnTheWay : HelpState::Nobody;
    });
    return anyoneDown || AnyPartnerFall() || !g_attempts.empty() || !g_rests.empty() || !g_raised.empty() ||
           !KeptNow().empty() || RunOrderCount() > 0 || KeepingFallen() || OutcomesPending() || FallsBusy() ||
           PlayerDownByUs();
}

void EndAllHelpUps(const char *why)
{
    const double now = ReadPlayTime().seconds;
    for (Attempt &attempt : g_attempts)
    {
        const auto helper = attempt.helper.get();
        const auto target = attempt.target.get();
        KeepHoldGlow(attempt.helperGlow, helper.get(), false, now);
        KeepHoldGlow(attempt.targetGlow, target.get(), false, now);
        if (helper)
            ReleaseDraw(helper.get());
        ReleaseRunnerStyle(helper.get());
        EndRunClear(attempt.helperId);
        EndRun(helper.get(), attempt.helperId, why, now);
        attempt.over = true;
        EndPair(attempt);
        if (attempt.raised)
        {
            NoteAnimation(attempt.targetId, false, why);
            continue; // told already
        }
        KeepDown(attempt, target.get(), false);
        PresentHelpUpEnd(attempt, false);
        Report(attempt, helper.get(), target.get(), HelpUpEnd::Abandoned, now, Paid{});
    }
    if (!g_attempts.empty())
        log::info("help: {} attempt(s) let go: {}", g_attempts.size(), why);
    FillAllHands();
    EndAllRunClear();
    LetFallenGo(why);
    LetAllUp();
    g_attempts.clear();
    g_rests.clear();
}

void EndHelpUpsFor(std::uint32_t targetId, const char *why)
{
    const double now = ReadPlayTime().seconds;
    std::size_t ended = 0;
    for (Attempt &attempt : g_attempts)
    {
        if (attempt.targetId != targetId || attempt.over)
            continue;
        const auto helper = attempt.helper.get();
        const auto target = attempt.target.get();
        KeepHoldGlow(attempt.helperGlow, helper.get(), false, now);
        KeepHoldGlow(attempt.targetGlow, target.get(), false, now);
        if (helper)
            ReleaseDraw(helper.get());
        ReleaseRunnerStyle(helper.get());
        EndRunClear(attempt.helperId);
        EndRun(helper.get(), attempt.helperId, why, now);
        attempt.over = true;
        EndPair(attempt);
        ++ended;
        if (attempt.raised)
        {
            NoteAnimation(attempt.targetId, false, why);
            continue; // told already
        }
        KeepDown(attempt, target.get(), false);
        PresentHelpUpEnd(attempt, false);
        Report(attempt, helper.get(), target.get(), HelpUpEnd::Abandoned, now, Paid{});
    }
    std::erase_if(g_attempts, [targetId](const Attempt &a) { return a.targetId == targetId && a.over; });
    if (ended > 0)
        log::info("help: {} attempt(s) for {:08X} let go: {}", ended, targetId, why);
    if (const auto *player = RE::PlayerCharacter::GetSingleton(); player && targetId == player->GetFormID())
    {
        // Every run order is a run to the player: no longer ours to help,
        // the helpers on their way are let go and sent back to the fight.
        for (std::size_t i = RunOrderCount(); i-- > 0;)
        {
            const std::uint32_t id = RunOrderHelperAt(i);
            RE::Actor *helper = RE::TESForm::LookupByID<RE::Actor>(id);
            EndRunOrder(id, why);
            if (helper)
                SendBackToFight(helper);
        }
        // A heal waiting to be taken is the player's: forgotten with the rest.
        ForgetHealOnPlayer();
    }
}

void ApplyBalance()
{
    // How often a fight, and whether the fallen stay down, are read from the
    // settings themselves: nothing of a help up under way rests on them.
    SetHelpKeys(CurrentSettings().helpKey, CurrentSettings().helpButton);
    if (g_attempts.empty())
        TakeBalance();
    else if (!g_balancePending)
    {
        g_balancePending = true;
        log::info("balance: changed in the menu -- taken once the help up under way ends");
    }
}

namespace
{

// The player at a full ring: the key in its place, bright where pressing it
// will do, and what the press does. With no key set, standing at a side for a
// second does it.
constexpr float kStandFor = 1.0f;
constexpr float kStandingBelow = 30.0f; // units a second
void AskThePlayer(Attempt &attempt, RE::Actor *player, RE::Actor *target, float seconds, bool &wantsKey)
{
    if (!attempt.heading)
        attempt.heading = target->GetAngleZ();
    HoldHeading(target, *attempt.heading);
    const bool firstPerson = InFirstPerson();
    std::string noSide;
    const bool here = attempt.state.clear && !Knocked(player) && PlayerInControl() && !InOurPair(attempt.helperId) &&
                      DistanceBetween(player, target) <= g_style.reach &&
                      (firstPerson || PlayerBySide(target, player, noSide));
    if (!noSide.empty() && !attempt.noSideSaid)
    {
        log::info("help: the player is by {} and no side will do, the key stays dim: {}", NameAndId(target), noSide);
        attempt.noSideSaid = true;
    }
    bool go = false;
    if (KeyShown())
    {
        // One press is for one fallen: the first by whom the player stands.
        const bool asks = here && !wantsKey;
        KeyInHelpUpRing(attempt.targetId, asks ? RingKey::Bright : RingKey::Dim, HelpKeyLabel());
        if (asks)
        {
            wantsKey = true;
            WantHelpKey(true);
            go = TakeHelpKeyPress() || (HoldMode() && HelpKeyHeld());
        }
    }
    else
    {
        const RE::NiPoint3 at = player->GetPosition();
        const bool still = seconds > 0.0f && at.GetDistance(attempt.stoodAt) <= kStandingBelow * seconds;
        attempt.stoodAt = at;
        attempt.stoodFor = here && still ? attempt.stoodFor + seconds : 0.0f;
        go = attempt.stoodFor >= kStandFor;
    }
    if (!go)
        return;
    attempt.stoodFor = 0.0f;
    KeyInHelpUpRing(attempt.targetId, RingKey::None);
    log::info("help: the player helps {} up from {:.0f} away, {:.1f} s after the ring was full{}", NameAndId(target),
              DistanceBetween(player, target), g_now - attempt.state.fullSince,
              firstPerson ? " -- in first person, no animation" : "");
    if (firstPerson)
    {
        RaiseNow(attempt, g_now);
        attempt.over = true;
    }
    else
    {
        attempt.pair = BeginPair(target, player, g_style.reach);
        attempt.pairClock = -1.0f;
        attempt.pairStalls = 0;
    }
}

} // namespace

void TickHelpUpFrame(float seconds)
{
    // What a defeat mod answers to a raise, with an attempt left or not.
    WatchRaiseAnswers();
    // Something of the game's took the flag off (seen in play with the probe):
    // put back the same frame, or they would stand up by themself.
    for (const KeptDown &seen : KeptNow())
    {
        const auto target = seen.handle.get();
        // One off for a save is looked at even if the flag is back: the mod put it there, and the save is over.
        if (!target ||
            (!seen.offForSave &&
             target->GetActorRuntimeData().boolFlags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery)) ||
            !PutsFlagBack(HoldOf(target.get()), seen.offForSave))
            continue;
        bool say = false;
        {
            const std::scoped_lock lock(g_keptLock);
            const auto kept = std::ranges::find(g_keptDown, seen.id, &KeptDown::id);
            if (kept == g_keptDown.end())
                continue;
            if (auto &flags = target->GetActorRuntimeData().boolFlags;
                !flags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery))
            {
                flags.set(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
                say = !kept->lost && !kept->offForSave;
                kept->lost = kept->lost || say;
            }
            kept->offForSave = false;
        }
        if (say)
            log::info("help: {} was let up by something else; kept down again", NameAndId(target.get()));
    }
    static bool wanted = false;
    if (g_attempts.empty())
    {
        if (wanted)
            WantHelpKey(false);
        wanted = false;
        return;
    }
    const auto lock = LockState();
    g_now += seconds;
    bool wantsKey = false;
    for (Attempt &attempt : g_attempts) // nothing below adds to the list or takes from it
    {
        if (attempt.over)
            continue;
        const auto helper = attempt.helper.get();
        const auto target = attempt.target.get();
        if (!attempt.pair)
        {
            if (RingFull(attempt.state) && helper && target && helper->IsPlayerRef() && !Down(helper.get()) &&
                !PairedBy(attempt.targetId) && WaitsForPair(target.get(), helper.get()))
                AskThePlayer(attempt, helper.get(), target.get(), seconds, wantsKey);
            else if (helper && target && helper->IsPlayerRef() && HoldMode() && !RingFull(attempt.state) &&
                     !Down(helper.get()))
            {
                // Holding: the key is listened for and kept from the game,
                // and the ring says to hold it.
                const bool byThem = DistanceBetween(helper.get(), target.get()) <= g_style.reach;
                if (byThem && !wantsKey)
                {
                    wantsKey = true;
                    WantHelpKey(true);
                }
                KeyInHelpUpRing(attempt.targetId, byThem ? RingKey::Bright : RingKey::Dim, HelpKeyLabel());
            }
            else if (attempt.heading)
            {
                attempt.heading.reset();
                attempt.stoodFor = 0.0f;
                KeyInHelpUpRing(attempt.targetId, RingKey::None);
                HelpUpRingMakesWay(attempt.targetId, false);
            }
            continue;
        }
        const auto raise = [&attempt] {
            RaiseNow(attempt, g_now);
            attempt.raised = true;
        };
        const PairStep step =
            StepPair(*attempt.pair, seconds, !helper || Down(helper.get()), Knocked(helper.get()), raise);
        if (step == PairStep::Going)
        {
            // A side is found and the helper goes to it: the ring has said
            // what it had to. While one is looked for it stays, whole.
            if (attempt.pair->stage != PairRun::Stage::Seek)
                HelpUpRingMakesWay(attempt.targetId, true);
            continue;
        }
        attempt.pair.reset();
        if (step == PairStep::Lost && !attempt.raised)
            HelpUpRingMakesWay(attempt.targetId, false);
        // Nothing will play: plainly, as without the animation.
        if (step == PairStep::NoPlay && !attempt.raised)
            raise();
        // Lost before the raise: back to the rule. The ring is full still,
        // and the next step says what becomes of it.
        attempt.over = step != PairStep::Lost || attempt.raised;
    }
    if (wanted && !wantsKey)
        WantHelpKey(false);
    wanted = wantsKey;
}

void NoteFallFrame()
{
    auto *player = RE::PlayerCharacter::GetSingleton();
    static bool wasDown = false;
    const bool isDown = player && BleedingOut(player) && HelpsThePlayer();
    if (isDown)
    {
        const std::vector<RE::Actor *> party = PartyNearby();
        NoteFallFight(player, party);
        KeepFallen(player);
        // From the frame of the fall, not from the next look.
        if (!wasDown)
            TurnFoes(player, FallFoeHandles(), party);
    }
    // That same frame, whether or not the looks go on.
    else if (wasDown && player)
        LetFallenGo(player->GetFormID(), "up, or dead");
    wasDown = isDown;
}

void LetFallenStandBeforeSave()
{
    g_stayDown.clear();
    for (const KeptDown &kept : KeptNow())
    {
        const auto target = kept.handle.get();
        if (!target || !ByAMod(HoldOf(target.get())))
        {
            TakeOff(kept.id);
            continue;
        }
        const std::scoped_lock lock(g_keptLock);
        if (const auto still = std::ranges::find(g_keptDown, kept.id, &KeptDown::id); still != g_keptDown.end())
        {
            target->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
            still->offForSave = true;
        }
    }
}

void LetKeptGo(std::uint32_t targetId, bool taken)
{
    if (taken)
    {
        const std::scoped_lock lock(g_keptLock);
        g_letGo.push_back(targetId);
    }
    if (TakeOff(targetId))
        log::info("help: {:08X} is kept down no more: a mod's word", targetId);
}

void ResetHelpUps()
{
    HideAllHelpUpRings();
    FillAllHands();
    WantHelpKey(false);
    ForgetRaiseAnswers();
    g_attempts.clear();
    g_rests.clear();
    g_raised.clear();
    {
        const std::scoped_lock lock(g_keptLock);
        g_keptDown.clear();
        g_letGo.clear();
    }
    g_stayDown.clear();
    g_foughtAt = -1000.0;
    g_justUp.clear();
    TakeBalance();
    g_unhelped.clear();
    g_downSince.clear();
    g_besideSince.clear();
    g_fallFighters.clear();
    g_fallFoes.clear();
    ForgetRunnerStyles();
    ForgetRuns();
    EndAllRunClear();
    LetFallenGo("a load");
    ForgetRunOrderRefusals();
    ForgetOutcomes();
}

} // namespace fhu::game
