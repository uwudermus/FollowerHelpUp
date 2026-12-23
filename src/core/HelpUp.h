// Our own code, first written in our fork of Follower Tactics (branch helpup-prompt).
#pragma once
// A follower raising one of the party from bleedout.
//
// Not a full heal: the one raised stands with a share of their health
// (30%), enough to fight on and less than a healing spell or a potion
// gives -- and never below the engine's own threshold for standing them
// up, which a record may set higher. Vanilla bleedout itself is left as it
// is; this only ends it sooner. The price is the helper's: someone must stay
// by the fallen, not knocked about, for a moment (3 s) in all, fighting on
// all the while within a small circle about them; a stagger or being pushed
// away only stops the count, which is the fallen's and goes on with whoever
// comes next, and an attempt that gets nowhere is given up (20 s). Only a
// raise that succeeds pays: a share of the helper's stamina, the engine's
// own value, so a stamina overhaul's exhaustion comes along with it. A set
// number of times a fight for each of them. No Skyrim.

#include "core/Approach.h"
#include "core/Settings.h"

#include <cstdint>

namespace fhu
{

// The tuning a player can change (one day a follower's traits, which would
// adjust these per follower; nothing here asks where they came from).
struct HelpUpStyle
{
    // How close the fallen must be: a step or two. Within it the rule
    // fires and the helper stays; further, it waits.
    float reach{200.0f};
    // How long the helper must stay by them, not knocked about, in all: it
    // adds up over the attempt (3 s since 2026-12-06, when a ring over the
    // fallen began to show it; in one go until 2026-12-11).
    double holdSeconds{3.0};
    // How long an attempt by them may take in all before it is given up.
    // Not a limit a helper under blows is meant to run into (at 6 s they
    // did, four times in seven): the end of one that is getting nowhere.
    double maxSeconds{20.0};
    // What a raise costs the helper: this share of their maximum stamina,
    // paid on success. Zero is free.
    float staminaCost{0.30f};
    // The share of their maximum health the one raised stands with
    // (decided 2026-12-04, after play: 30%).
    float raiseHealth{0.30f};
    // After an attempt given up, how long the helper fights on before
    // trying again.
    double restSeconds{5.0};
    // A helper whose own health is under this share of their maximum lets
    // go and fights on: not worth going down for.
    float bailHealth{0.25f};
    // While they hold by the fallen, this share of the health the helper
    // loses is given back to them: bent over someone, they are covered.
    float shield{0.5f};

    static constexpr float kReachMin = 100.0f, kReachMax = 600.0f;
    static constexpr double kHoldMin = 0.0, kHoldMax = 10.0;
    static constexpr double kMaxMin = 1.0, kMaxMax = 30.0;
    static constexpr float kCostMin = 0.0f, kCostMax = 1.0f;
    static constexpr float kRaiseMin = 0.05f, kRaiseMax = 0.9f;
    static constexpr double kRestMin = 0.0, kRestMax = 30.0;
    static constexpr float kBailMin = 0.0f, kBailMax = 0.9f;
    static constexpr float kShieldMin = 0.0f, kShieldMax = 1.0f;

    [[nodiscard]] HelpUpStyle Clamped() const noexcept;
    [[nodiscard]] bool operator==(const HelpUpStyle &) const = default;
};

// The tuning the ini's [Balance] describes: its seconds as they are, its
// percents as shares, everything else the defaults.
[[nodiscard]] HelpUpStyle StyleOf(const Settings &settings) noexcept;

enum class HelpUpEnd : std::uint8_t
{
    None,       // still at it
    Raised,     // they stood the moment out: the fallen is raised
    AlreadyUp,  // the fallen stood up some other way: a heal, the engine's own recovery
    TargetGone, // the fallen is dead or unloaded
    HelperDown, // the helper is bleeding out, dead or unloaded
    Timeout,    // not a clear moment by them in the time allowed
    Unreached,  // run over to them, and not there in time or not getting closer
    HelperHurt, // the helper's own health is too low to go on
    CombatOver, // the fight ended; the engine stands them up itself
    Abandoned,  // the save or a load ended it
    WalkedAway, // the player helping stayed out of reach, on their feet, a while (kWalkAwaySeconds)
    Strayed,    // a follower helping stayed out of reach, on their feet, a while (kStraySeconds)
    CalledAway, // a follower helping another was sent to the fallen player instead (core/Choose.h)
    MadeWay     // a follower still on the way: the player stands by the fallen already (core/Choose.h)
};

// The player helping who is out of reach this long, on their feet, has
// walked off and lets go (HelpUpEnd::WalkedAway).
inline constexpr double kWalkAwaySeconds = 3.0;
// A follower helping who is out of reach this long, on their feet, was
// pulled away by the fight: they are the helper no more, and another may come.
inline constexpr double kStraySeconds = 2.0;
// The ring full and a paired animation to come (game/HelpUpPair.h): the
// fallen stays down until it plays, this long at the most, and is then
// raised without it (the user, 2026-12-19). A helper knocked about or a step
// away just then has kFullGraceSeconds more to come back.
inline constexpr double kFullWaitSeconds = 10.0;
inline constexpr double kFullGraceSeconds = 5.0;
[[nodiscard]] const char *ToString(HelpUpEnd end) noexcept;

// Whether the helper should rest from helping after this end.
[[nodiscard]] bool RestsAfter(HelpUpEnd end) noexcept;

struct HelpUpState
{
    double startedAt{0.0};
    double deadline{0.0};
    // How long they have stayed by them, not knocked about, in all: it adds
    // up over the attempt, and a knock or a step too far only stops it
    // adding (until 2026-12-11 it began again from nothing).
    double held{0.0};
    double lastStepAt{0.0}; // the last step, for how long the one before it lasted
    double outOfCombatSince{-1.0}; // the helper first seen out of the fight; -1 while in it
    // Run to help up, from further than the reach: the walk over first, as
    // a walk's (core/Approach.h -- its time by the distance, its stall, its
    // clocks standing still while knocked about), and the moment by them
    // once within reach.
    bool walking{false};
    ApproachState walk{};
    // What broke the moment by them, for the log: how many times a clear
    // stretch was ended by a knock, and by a step out of reach. A knock
    // that lasts several ticks is one.
    int knocks{0};
    int strays{0};
    bool clear{true}; // the last step was a clear one
    bool inReach{true}; // the last step found them within reach, knocked or not
    // The helper out of reach and on their feet since they were last within
    // it: how long, in all. A knock adds nothing to it.
    double awayFor{0.0};
    // When the time by them was first seen to be all there; -1 before that.
    double fullSince{-1.0};
    // The full ring waited for a paired animation (HelpUpSeen::fullWaits).
    bool waited{false};
};

// The time by the fallen is all there: their ring is full.
[[nodiscard]] inline bool RingFull(const HelpUpState &state) noexcept { return state.fullSince >= 0.0; }

// The time is spent or short again: the ring is not full, and waited for nothing.
inline void EmptyRing(HelpUpState &state) noexcept
{
    state.fullSince = -1.0;
    state.waited = false;
}

// An attempt begun `distance` from the fallen. With `run`, and from further
// than the reach, a walk over comes first, bounded by `maxWalkSeconds`.
// `held`: the time already stood by this fallen in earlier attempts, since
// they went down -- the time is theirs, and whoever comes goes on from it.
[[nodiscard]] HelpUpState BeginHelpUp(double now, const HelpUpStyle &style, float distance = 0.0f, bool run = false,
                                      double maxWalkSeconds = kApproachMaxSeconds, double held = 0.0) noexcept;

// Whether one helped up `times` times this fight has had all the help there
// is for them until the next; `limit` 0 is no limit.
[[nodiscard]] constexpr bool HelpedEnough(int times, int limit) noexcept { return limit > 0 && times >= limit; }

// What the game reads each tick while an attempt lasts.
struct HelpUpSeen
{
    bool targetPresent{true}; // alive, loaded
    bool targetDown{true};    // still bleeding out
    float distance{0.0f};     // helper to the fallen, centre to centre
    bool helperAble{true};    // alive, loaded, not bleeding out
    bool helperInCombat{true};
    bool helperKnocked{false}; // staggered, knocked down, getting up, ragdolled
    // The helper's health as a share of their maximum.
    float helperHealthShare{1.0f};
    // The helper is the player: out of reach a while on their feet they have
    // walked off (WalkedAway, no rest after), where a follower was pulled away
    // (Strayed, and a rest). A blow that throws either back only pauses it.
    bool helperLeavesWhenAway{false};
    // The ring full, the raise waits for the paired animation
    // (kFullWaitSeconds). Without it the raise comes with the full ring.
    bool fullWaits{false};
    // Another helper's animation with this fallen is under way: the raise is
    // theirs.
    bool pairedByAnother{false};
};

// The step from what is seen. Everything that makes the raise pointless or
// impossible is asked first; a knock or a step too far stops the time by
// them adding up rather than ending the attempt, and only the helper's own
// health, the fight ending or the time allowed does.
[[nodiscard]] HelpUpEnd AdvanceHelpUp(HelpUpState &state, const HelpUpSeen &seen, double now,
                                      const HelpUpStyle &style) noexcept;

// Whether an attempt that ends so raises the fallen all the same: their ring
// was full and only the animation was waited for, so the raise is earned
// whatever became of the helper -- walked off, pulled away, down, too hurt, or
// out of time (the user, 2026-12-19). Not one who is gone or up already, not
// as the fight ends (the engine stands them up), and never without the wait.
[[nodiscard]] bool FullRingRaises(const HelpUpState &state, const HelpUpSeen &seen, HelpUpEnd end) noexcept;

// How far the time by them has come, 0 to 1, for the look of it (a ring
// over the fallen filling as the helper stays): the share of `holdSeconds`
// stood so far, waiting where it is while the helper is still running over
// or the last step was a broken one. A moment of no length is always full
// once they are there.
[[nodiscard]] float HelpUpProgress(const HelpUpState &state, double now, const HelpUpStyle &style) noexcept;

// How fast that share grows between two steps, per second, for a ring drawn
// every frame but told only at each step: nothing while running over or
// while the last step was a broken one.
[[nodiscard]] float HelpUpFillRate(const HelpUpState &state, const HelpUpStyle &style) noexcept;

// How close a combat area holds a helper to the fallen: on the way 100,
// well inside the reach, so that they come into the ring and not to its
// edge; by the fallen, room to fight -- 180, 20 inside a reach of 200 so a
// step at its edge does not take them out of the ring (the user,
// 2026-12-18: held within 100, an archer stood idle by the fallen player).
// Never less than the way's 100.
inline constexpr float kWayRadius = 100.0f;
inline constexpr float kFightRadius = 180.0f;
inline constexpr float kFightRadiusInside = 20.0f;
[[nodiscard]] float HoldRadius(bool walking, float reach) noexcept;

// How much health to give back to a helper holding by the fallen, who had
// `before` at the last step and has `now`: `share` of what they lost, all of
// it at the most, and nothing if they lost nothing.
[[nodiscard]] float ShieldRefund(float before, float now, float share) noexcept;

// The health at which the engine stands someone up from bleedout: their
// own value where the record overrides it (an NPC's Bleedout Override),
// else the game's share (fBleedoutDefault, 0.15 in Skyrim.esm) of their
// maximum health -- as 1.6.1170's 26389 works it out.
[[nodiscard]] float BleedoutThreshold(bool overridden, float overrideHealth, float defaultShare,
                                      float maxHealth) noexcept;

// The least a raise restores, whatever the fallen has. The engine stands
// someone up when health is restored to them -- the check is in that call --
// not when their health is merely over the threshold: one who lay with
// health enough was "raised" by +0, which is no call at all, and stayed down
// (seen in play 2026-12-11).
inline constexpr float kRaiseNudge = 1.0f;

// How much health to restore to raise them: up to `share` of their maximum,
// or a point over the engine's threshold where that is higher, so they do
// stand; and kRaiseNudge at the least, if they are there already (the engine
// itself does not restore past their maximum). Nothing only for one with no
// health to have.
[[nodiscard]] float RaiseAmount(float currentHealth, float maxHealth, float threshold, float share) noexcept;

} // namespace fhu
