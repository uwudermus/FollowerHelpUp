#pragma once
// Who runs to whom. Each tick the game says who of the party is down and
// what is true of every follower still standing; this pairs them. It stands
// where a rule written by the player would in Follower Tactics: there is no
// rule here, a follower who can help does. No Skyrim.

#include "core/Ids.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace fhu
{

// Nobody runs to one who fell less than this long ago: the fall and its
// animation play out first (the user, 2026-12-13: a follower standing by
// raised the player the moment they touched the ground).
inline constexpr double kHelpDelaySeconds = 1.0;

// One of the party in bleedout, alive and loaded.
struct FallenSeen
{
    ActorId id{0};
    bool raisedThisFight{false}; // as often as they may be (core/HelpUp.h, HelpedEnough)
    bool beingHelped{false};     // as many as they take are on their way or by them already
    bool first{false};           // helped before anyone else down: the player
    double downFor{kHelpDelaySeconds}; // how long since they were first seen down
    ActorId lastFailed{0};       // whose attempt for them last came to nothing; 0 for nobody's
    // One entry for each attempt for them that came to nothing, by whom:
    // fewer of them goes first (one who keeps failing does not keep others
    // from trying).
    std::vector<ActorId> failures;    // Stood up a moment ago (kRaiseSettleSeconds, game side): nobody goes
    // to them yet, once a fight or not -- a defeat mod keeps the player
    // "down" a moment after the raise, and a second helper would raise
    // them again and be paid twice.
    bool justRaised{false};
};

// A follower who might help.
struct HelperSeen
{
    ActorId id{0};
    bool able{true}; // alive, loaded, not in bleedout themself
    // In the animation of a raise: still being pulled up, or pulling. They go
    // to nobody till it is over, not to the player either (the user,
    // 2026-12-20: one just raised had half the ring of the next filled
    // before they stood).
    bool inRaise{false};
    bool inCombat{true};
    // In the fight at some look since the player went down (game side). To
    // the fallen player such a one goes in combat or not: under the run order
    // and a while after it they are out of combat by the mod's doing.
    bool foughtThisFall{false};
    bool busy{false};    // already helping someone
    bool resting{false}; // fighting on after an attempt given up
    float stamina{0.0f};
    float staminaCost{0.0f}; // what a raise would cost them, in points
    // Their health as a share of their maximum, and the least of it they
    // need to go: one badly hurt themself fights on (core/HelpUp.h,
    // bailHealth).
    float healthShare{1.0f};
    float minHealthShare{0.0f};
    // How far this follower runs to help: their own, from the menu, or the
    // ini's. Zero: they never help.
    float runDistance{0.0f};
    // Whether they can be drawn through the fight at all (game/CombatArea.h).
    // Where not, they help only someone they already stand by.
    bool canRun{true};
    // How far they are from each of the fallen, in the order of that list.
    std::vector<float> distanceTo;
};

// Why a follower is not the one to help someone who is down: for the log,
// which says it when nobody runs.
enum class NoHelp : std::uint8_t
{
    None,          // they can help
    Self,          // the one down is themself
    Down,          // dead, unloaded or in bleedout too
    GettingUp,     // in the animation of a raise, not on their own feet yet
    NotInFight,    // not in combat: nothing to draw them through
    Busy,          // already helping someone
    Resting,       // fighting on after an attempt given up
    SwitchedOff,   // their run distance is 0
    Hurt,          // their own health is too low
    Tired,         // not the stamina a raise costs
    NoDistance,    // how far they are is not known, or is not a number
    TooFar,        // further than they run
    CannotBeDrawn, // further than a step or two, where followers cannot be drawn
};
[[nodiscard]] const char *ToString(NoHelp why) noexcept;

// Why `helper` does not help the one of the fallen at `fallenIndex` (their
// place in the list `distanceTo` follows), whose id is `fallenId`; None when
// they can. The first reason that holds, in the order above. With
// `fallenFirst` (the player down) neither Resting nor Tired holds them back.
[[nodiscard]] NoHelp WhyNoHelp(const HelperSeen &helper, std::size_t fallenIndex, ActorId fallenId,
                               float holdReach, bool fallenFirst = false) noexcept;

struct Pairing
{
    ActorId helper{0};
    ActorId fallen{0};
    float distance{0.0f};

    friend bool operator==(const Pairing &, const Pairing &) = default;
};

// The pairs to begin now: the fallen marked `first` (the player) before
// anyone else, then the helper who failed that fallen fewest times, then
// one who did not fail them last before the one who did, then nearest first. A fallen takes one helper and a
// helper one fallen. A pair is possible when the fallen is neither raised
// this fight nor being helped and has been down kHelpDelaySeconds, and the helper is able, in the fight, not
// busy, not resting, has the stamina (neither asked of one going to the
// player), and stands within their own run
// distance -- and within `holdReach` where they cannot be drawn. Of the
// possible pairs the nearest is taken first, then the nearest of what is
// left; an equal distance goes to the lower helper id, then the lower
// fallen id, so the answer does not depend on the order asked in.
[[nodiscard]] std::vector<Pairing> ChooseHelpers(std::span<const FallenSeen> fallen,
                                                 std::span<const HelperSeen> helpers, float holdReach);

// A follower already helping another follower, as the player lies down:
// how far from the player, how long their hold by the other has left (a
// great number while still on the way), and why they would not go to the
// player were they free (WhyNoHelp with `busy` false).
struct BusyHelperSeen
{
    ActorId id{0};
    float distanceToPlayer{0.0f};
    double holdLeft{0.0};
    NoHelp ifFree{NoHelp::None};
};

// One this close to standing the other up finishes first.
inline constexpr double kFinishFirstSeconds = 1.0;

// The player first (the user, 2026-12-18): with `player` (the fallen marked
// `first`) down past kHelpDelaySeconds, neither raised this fight nor just
// raised, and nobody on the way to them or by them (`playerHasHelper`), the
// nearest busy follower who could go to them and has more than
// kFinishFirstSeconds left by the other is called off; 0 for nobody. Asked
// after the free ones were sent: one sent this look is a helper.
[[nodiscard]] ActorId CallOffForPlayer(const FallenSeen &player, bool playerHasHelper,
                                       std::span<const BusyHelperSeen> busy) noexcept;

// A fallen follower whose only helper is a follower still on the way, as the
// player stands: why the player would not help them were the place free
// (WhyNoHelp), how long the player has stood within reach of them, and how
// far away.
struct RunToSeen
{
    ActorId fallen{0};
    NoHelp ifPlayer{NoHelp::None};
    double besideFor{0.0};
    float distance{0.0f};
};

// The player stands by one of the fallen this long before a follower running
// to them makes way: one only passing takes nobody's help from them.
inline constexpr double kTakeOverSeconds = 1.0;

// The player before one still running (the user, 2026-12-22: a helper stuck
// between trees kept the player beside the fallen from helping): whose runner
// makes way, the nearest to the player; 0 for nobody's. One by the fallen
// already finishes -- theirs are not among the `runs`.
[[nodiscard]] ActorId PlayerTakesOver(std::span<const RunToSeen> runs) noexcept;

} // namespace fhu
