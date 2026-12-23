#pragma once
#include <cstdint>
// The player's own fall, for a game with no death-alternative mod: the
// player goes down into the engine's bleedout as a follower does, followers
// help them up as they help each other, a fight won while they lie there
// stands them up, and if nobody comes in time the player dies after all.
// This is the rule of it; the flag that keeps the player alive is the game
// side's (game/OwnFall.h). No Skyrim.

namespace fhu
{

// Whether the own fall is on: the menu's switch, no death-alternative mod
// in the load order (any it knows, supported or not: two writers of one flag
// fight), no vanilla brawl running (a brawl puts the player down itself),
// and not in a beast form (a werewolf, a werebear or a vampire lord has no bleedout).
[[nodiscard]] bool OwnFallOn(bool switchOn, bool defeatMod, bool brawl, bool beast) noexcept;

// How long the player may lie there with no helper by them before they die
// after all: the time a helper stands by them is not counted. A follower runs over and stands by them for 3 s
// in a usual fall; this leaves room for one who must come from afar.
inline constexpr double kOwnFallWaitSeconds = 20.0;
// However many helpers come and go, never longer than this (Last Man
// Standing caps its hold the same way).
inline constexpr double kOwnFallMaxSeconds = 90.0;
// The fight over for this long, a follower standing: won, and the player
// stands up. Combat blinks off and on; Last Man Standing asks twice too.
inline constexpr double kOwnFallCalmSeconds = 3.0;
// Every follower in the fight down for this long: nobody is left to come,
// and the player dies then. Long enough that one look's slip is not a death.
inline constexpr double kOwnFallWipeSeconds = 2.0;

// Down this long with no fight seen, as they fell or since: it was a fall, a
// trap, a burn after the fight -- deadly, and at once rather than after a
// wait beside followers who do not help out of combat. Long enough for a
// fight to begin around one struck down from hiding.
inline constexpr double kOwnFallNoFightSeconds = 3.0;

// What one look sees.
struct OwnFallSeen
{
    bool down{false};             // the player lies in bleedout by the own fall
    bool helped{false};           // a helper has reached them and is at it (one only on the way is not)
    bool partyFighting{false};    // the player or a follower is in combat
    bool followerStanding{false}; // a follower nearby is on their feet
    bool partyDown{false};        // a follower in bleedout, and none of those in the fight on their feet
    // How long they may lie there with nobody helping them up: the balance's
    // (core/Settings.h, FallWaitSeconds).
    double waitSeconds{kOwnFallWaitSeconds};
    // The player was in combat on the frame they went down: a fight, even if
    // it is over by the first look.
    bool foughtAtFall{false};
    // A follower nearby on their feet who was in the fight at some look of
    // this fall. A follower who stood by and never fought won nothing.
    bool fighterStanding{false};
    // How many of the foes seen fighting the party from the frame of this
    // fall on are alive and about. 0: every one is dead or gone, whoever saw
    // to it (guards, a dog), or none was seen -- nobody was left to fight.
    int foesLeft{0};
    // No follower on their feet near or in the fight, and nobody on the way:
    // nobody who could come.
    bool nobodyToCome{false};
};

// Why the player died, for the log.
enum class OwnFallDeath
{
    None,
    NobodyCame, // nobody at helping them up in time
    PartyDown,  // every follower in the fight down too
    Cap,        // down for the longest a fall may last
    NoFight,    // no fight in it: a fall, a trap
    NobodyLeft, // no follower near or in the fight, nobody on the way
};

enum class OwnFallEnd
{
    None,
    Die,     // nobody came in time, or the cap: once per fall
    StandUp, // the fight was won while they lay there: once per fall (should
             // it not take, the cap still ends the fall)
};

class OwnFallWait
{
  public:
    // Each look, by the mod's clock.
    [[nodiscard]] OwnFallEnd Step(const OwnFallSeen &seen, double now) noexcept;

    // Why the last Die was said; None before it, and after Forget.
    [[nodiscard]] OwnFallDeath Death() const noexcept
    {
        return death_;
    }

    // How long of it nobody has been at helping them up, nor the fight being
    // won: what is held against the wait.
    [[nodiscard]] double Waited() const noexcept
    {
        return waited_;
    }

    // How long the player has lain there, by `now`; 0 when not down.
    [[nodiscard]] double Since(double now) const noexcept;

    // A load or a new game: whatever lay there before is gone.
    void Forget() noexcept;

  private:
    OwnFallEnd Die(OwnFallDeath why) noexcept;

    double downSince_{-1.0};
    double calmSince_{-1.0};
    bool fought_{false}; // a fight went on at some point of this fall
    bool calmStanding_{false}; // a follower stood all through this calm
    bool calmFighter_{false};  // one who fought in this fall stood all through this calm
    bool stood_{false};  // the stand-up was said: not again, and the cap still holds
    bool ended_{false};
    double partyDownSince_{-1.0};
    double aloneSince_{-1.0};
    double waited_{0.0};
    double lastAt_{0.0};
    bool lastHelped_{false};
    OwnFallDeath death_{OwnFallDeath::None};
};

// The FHU side of the Revenge and Respawn handshake (RevengeRespawn.esp, the
// respawn mod whose player script waits to be told). The two talk in
// two globals of its plugin:
//   DefeatRevenge_FhuState - FHU writes: 0 nothing, 1 the own fall holds the
//                            player down, 2 the fall is lost (defeat handed
//                            over); Revenge and Respawn writes 3 while it holds
//                            the down itself (its own route, a beast-form fall
//                            for one) and FHU keeps out until it is back to 0;
//   DefeatRevenge_FhuTaken - Revenge and Respawn writes: 1 once it has taken
//                            the defeat.
// What it decides: when a down is claimed (State 1), when the fall is handed
// over (State 2), whether Revenge and Respawn took it (Taken 1), when the wait
// is over with no answer (the fall becomes a death as it was before the
// pairing) and when everything is quiet again (State 0: the player up again, or
// a load). No Skyrim.
enum class RrStep : std::uint8_t
{
    None,
    Claim,        // the own fall has taken a down: write State 1 (and Taken 0)
    HandOff,      // the fall is lost: write State 2 (and Taken 0); the wait for Taken begins
    Taken,        // Revenge and Respawn answered Taken 1: it has the defeat
    KillFallback, // the wait is over with no answer: the fall becomes a death as before
    Clear,        // the down is over without a defeat (down no longer held), or the player is up: write State 0
};

class RrHandshake
{
  public:
    // However long Revenge and Respawn has to take the defeat. Its player
    // script sees State 2 on its next look (0.5 s) and answers Taken 1; the
    // wait is generous because the VM can hold its stack for seconds (3-8 s
    // seen on this setup, and it can be held twice over between the look and
    // the answer) -- an answered fall pays none of it.
    inline static constexpr double kTakenWaitSeconds = 45.0;

    // Revenge and Respawn is paired (the handshake globals were found at data load).
    void Paired(bool paired) noexcept
    {
        paired_ = paired;
    }
    [[nodiscard]] bool Paired() const noexcept
    {
        return paired_;
    }

    // A down is claimed (State 1 written) and neither handed over nor cleared since.
    [[nodiscard]] bool Claimed() const noexcept
    {
        return claimed_;
    }

    // Once a frame while the own fall holds the player down: true while it
    // does (PlayerDownByOwnFall). Claim once for each down; Clear once when a
    // claimed down ends without being handed over (the player stood up).
    [[nodiscard]] RrStep Down(bool down) noexcept;

    // The fall is lost (the wait is over, or the switch went off while down).
    // HandOff once per fall; None when not paired or already handed over.
    [[nodiscard]] RrStep HandOff(double now) noexcept;

    // Once a frame while the defeat is handed over: taken is the Taken global
    // read (1 = taken). Taken once when it says so, or KillFallback once when
    // kTakenWaitSeconds has passed without it.
    [[nodiscard]] RrStep Poll(bool taken, double now) noexcept;

    // The player is up again (or a game is loaded): Clear when a claim or a
    // handoff was still on record, otherwise None. Forgets the fall.
    [[nodiscard]] RrStep Up() noexcept;

  private:
    bool paired_{false};
    bool claimed_{false}; // State 1 written for this down and no HandOff yet
    bool handed_{false};  // State 2 written, the answer not yet in
    bool settled_{false}; // Taken seen, or the kill fallback taken
    double handedAt_{0.0};
};

} // namespace fhu
