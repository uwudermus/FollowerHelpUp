// The player's own fall, for those with no death-alternative mod
// (core/OwnFall.h): when it is on at all, and how the wait for a helper
// ends. No Skyrim.

#include "core/OwnFall.h"

#include <catch2/catch_test_macros.hpp>

using namespace fhu;

namespace
{

// Down, nobody helping, the fight going on, a follower who fought in it
// still standing.
OwnFallSeen Fighting(bool helped = false)
{
    return {.down = true, .helped = helped, .partyFighting = true, .followerStanding = true, .fighterStanding = true};
}

OwnFallSeen Calm(bool followerStanding = true)
{
    return {.down = true,
            .helped = false,
            .partyFighting = false,
            .followerStanding = followerStanding,
            .fighterStanding = followerStanding};
}

// Calm, with a follower near who never fought in it, and `foesLeft` of the
// foes of the fall alive.
OwnFallSeen CalmByStander(int foesLeft)
{
    OwnFallSeen seen = Calm(true);
    seen.fighterStanding = false;
    seen.foesLeft = foesLeft;
    return seen;
}

constexpr OwnFallSeen kUp{};

} // namespace

TEST_CASE("the own fall is on only when asked for, with no defeat mod, outside a brawl and a beast form", "[ownfall]")
{
    REQUIRE(OwnFallOn(/*switchOn*/ true, /*defeatMod*/ false, /*brawl*/ false, /*beast*/ false));
    REQUIRE_FALSE(OwnFallOn(false, false, false, false));
    // Another mod decides what a fall is: two writers of one flag fight.
    REQUIRE_FALSE(OwnFallOn(true, true, false, false));
    // A vanilla brawl puts the player down itself, and that is not a death.
    REQUIRE_FALSE(OwnFallOn(true, false, true, false));
    // A werewolf, a werebear or a vampire lord has no bleedout of its own.
    REQUIRE_FALSE(OwnFallOn(true, false, false, true));
}

TEST_CASE("nobody came in time while the fight goes on: the player dies; a stand-up starts the wait over", "[ownfall]")
{
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 100.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(), 100.0 + kOwnFallWaitSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(), 100.0 + kOwnFallWaitSeconds) == OwnFallEnd::Die);

    OwnFallWait fresh;
    REQUIRE(fresh.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(fresh.Step(kUp, 5.0) == OwnFallEnd::None);
    REQUIRE(fresh.Step(Fighting(), 10.0) == OwnFallEnd::None);
    REQUIRE(fresh.Step(Fighting(), 10.0 + kOwnFallWaitSeconds - 0.5) == OwnFallEnd::None);
}

TEST_CASE("only the time with nobody by them counts towards the end; a helper by them stops the clock", "[ownfall]")
{
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(), 10.0) == OwnFallEnd::None);
    // By them from 10 to 30: none of it counts.
    REQUIRE(wait.Step(Fighting(true), 10.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(true), 30.0) == OwnFallEnd::None);
    REQUIRE(wait.Waited() == 10.0);
    // Gone again: the clock goes on from 10, not from nothing.
    REQUIRE(wait.Step(Fighting(), 30.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(), 30.0 + kOwnFallWaitSeconds - 10.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(), 30.0 + kOwnFallWaitSeconds - 10.0) == OwnFallEnd::Die);
    REQUIRE(wait.Death() == OwnFallDeath::NobodyCame);
}

TEST_CASE("helpers who keep setting out and never arrive do not hold the end off", "[ownfall]")
{
    // From play (2026-12-13 19:42): one attempt after another, none reaching
    // the player, and the wait never ran out -- 84 s down, to the cap. A
    // helper only on the way is not `helped`.
    OwnFallWait wait;
    for (double t = 0.0; t < kOwnFallWaitSeconds - 1e-9; t += 0.5)
        REQUIRE(wait.Step(Fighting(), t) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(), kOwnFallWaitSeconds) == OwnFallEnd::Die);
}

TEST_CASE("however many helpers come and go, the player lies there no longer than the cap", "[ownfall]")
{
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(true), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(true), kOwnFallMaxSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(true), kOwnFallMaxSeconds) == OwnFallEnd::Die);
}

TEST_CASE("the fight won while the player lies there: they stand up once it has stayed over a moment", "[ownfall]")
{
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), 5.0) == OwnFallEnd::None);
    // Combat blinks off and on: the calm starts over.
    REQUIRE(wait.Step(Fighting(), 6.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), 7.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), 7.0 + kOwnFallCalmSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), 7.0 + kOwnFallCalmSeconds) == OwnFallEnd::StandUp);
    // Said once: what comes after is the game's.
    REQUIRE(wait.Step(Calm(), 7.0 + kOwnFallCalmSeconds + 0.5) == OwnFallEnd::None);
}

TEST_CASE("a calm that is about to stand them up holds the death off", "[ownfall]")
{
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), kOwnFallWaitSeconds - 1.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), kOwnFallWaitSeconds) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), kOwnFallWaitSeconds - 1.0 + kOwnFallCalmSeconds) == OwnFallEnd::StandUp);
}

TEST_CASE("no stand-up without a follower on their feet, or without a fight at all", "[ownfall]")
{
    // Everyone down and the enemies gone: nobody won, the wait runs out.
    OwnFallWait alone;
    REQUIRE(alone.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(alone.Step(Calm(false), 1.0) == OwnFallEnd::None);
    REQUIRE(alone.Step(Calm(false), 1.0 + kOwnFallCalmSeconds) == OwnFallEnd::None);
    REQUIRE(alone.Step(Calm(false), kOwnFallWaitSeconds) == OwnFallEnd::Die);

}

TEST_CASE("down with no fight in it -- a fall, a trap -- is death after a moment, not a wait", "[ownfall]")
{
    // The user, 2026-12-13: damage outside a fight stays deadly. Until then
    // the player lay the whole wait beside followers who, out of combat,
    // never help, and died at the end of it.
    OwnFallWait trap;
    REQUIRE(trap.Step(Calm(), 0.0) == OwnFallEnd::None);
    REQUIRE(trap.Step(Calm(), kOwnFallNoFightSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(trap.Step(Calm(), kOwnFallNoFightSeconds) == OwnFallEnd::Die);
    REQUIRE(trap.Death() == OwnFallDeath::NoFight);

    // A fight that begins within that moment (struck down from hiding, the
    // party not yet in combat) is a fight: the wait is the usual one.
    OwnFallWait ambush;
    REQUIRE(ambush.Step(Calm(), 0.0) == OwnFallEnd::None);
    REQUIRE(ambush.Step(Fighting(), 1.0) == OwnFallEnd::None);
    REQUIRE(ambush.Step(Fighting(), kOwnFallNoFightSeconds + 1.0) == OwnFallEnd::None);
    REQUIRE(ambush.Step(Fighting(), kOwnFallWaitSeconds) == OwnFallEnd::Die);
    REQUIRE(ambush.Death() == OwnFallDeath::NobodyCame);
}

TEST_CASE("struck down by the last blow of a fight, with the fight over before the first look: it was a fight", "[ownfall]")
{
    // The look comes every half second and may miss the fight's end; the
    // game says whether the player was in combat on the frame they fell.
    // Nobody of ours read in the fight at any look and no foe seen: nobody
    // was left to fight, and a follower standing by won it.
    OwnFallSeen calm = Calm();
    calm.fighterStanding = false;
    calm.foughtAtFall = true;
    OwnFallWait wait;
    REQUIRE(wait.Step(calm, 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(calm, kOwnFallCalmSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(calm, (std::max)(kOwnFallCalmSeconds, kOwnFallNoFightSeconds)) == OwnFallEnd::StandUp);
}

TEST_CASE("an end is said once; a load forgets the fall", "[ownfall]")
{
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(), kOwnFallWaitSeconds) == OwnFallEnd::Die);
    REQUIRE(wait.Step(Fighting(), kOwnFallWaitSeconds + 0.5) == OwnFallEnd::None);

    OwnFallWait loaded;
    REQUIRE(loaded.Step(Fighting(), 0.0) == OwnFallEnd::None);
    loaded.Forget();
    REQUIRE(loaded.Step(Fighting(), kOwnFallWaitSeconds) == OwnFallEnd::None);
    REQUIRE(loaded.Since(kOwnFallWaitSeconds + 1.0) == 1.0);
}

TEST_CASE("a stand-up that did not take is not asked again, and the cap still ends the fall", "[ownfall]")
{
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), 1.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), 1.0 + kOwnFallCalmSeconds) == OwnFallEnd::StandUp);
    // Still down a look later: no second stand-up, and no end before the cap.
    REQUIRE(wait.Step(Calm(), 1.5 + kOwnFallCalmSeconds) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), kOwnFallMaxSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), kOwnFallMaxSeconds) == OwnFallEnd::Die);
}

TEST_CASE("the whole party down when the fight ends is no win, even once the engine stands a follower up", "[ownfall]")
{
    // From play (2026-12-13 17:20): both followers went down, the enemies
    // left the fallen, and the engine stood a follower up out of combat.
    const OwnFallSeen wiped{.down = true, .partyFighting = true, .followerStanding = false};
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(wiped, 8.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(false), 10.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(true), 14.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(true), 14.0 + kOwnFallCalmSeconds + 1.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(true), kOwnFallWaitSeconds) == OwnFallEnd::Die);

    // A follower still on their feet as it ends is a win, as before.
    OwnFallWait won;
    REQUIRE(won.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(won.Step(wiped, 2.0) == OwnFallEnd::None);
    REQUIRE(won.Step(Fighting(), 4.0) == OwnFallEnd::None);
    REQUIRE(won.Step(Calm(true), 6.0) == OwnFallEnd::None);
    REQUIRE(won.Step(Calm(true), 6.0 + kOwnFallCalmSeconds) == OwnFallEnd::StandUp);
}

TEST_CASE("every follower in the fight down for a moment: the player dies then, not at 20 s", "[ownfall]")
{
    // From play (2026-12-13 17:19:43): the player down, then both followers.
    const OwnFallSeen allDown{.down = true, .partyFighting = true, .partyDown = true};
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(allDown, 7.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(allDown, 7.0 + kOwnFallWipeSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(allDown, 7.0 + kOwnFallWipeSeconds) == OwnFallEnd::Die);
    REQUIRE(wait.Death() == OwnFallDeath::PartyDown);
    REQUIRE(wait.Step(allDown, 7.5 + kOwnFallWipeSeconds) == OwnFallEnd::None);
}

TEST_CASE("one follower on their feet again within the moment: no death yet, and the count starts over", "[ownfall]")
{
    const OwnFallSeen allDown{.down = true, .partyFighting = true, .partyDown = true};
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(allDown, 1.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Fighting(), 1.0 + kOwnFallWipeSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(allDown, 1.0 + kOwnFallWipeSeconds) == OwnFallEnd::None);
    REQUIRE(wait.Step(allDown, 1.0 + 2.0 * kOwnFallWipeSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(allDown, 1.0 + 2.0 * kOwnFallWipeSeconds) == OwnFallEnd::Die);
}

TEST_CASE("each death says why: nobody came, or the cap", "[ownfall]")
{
    OwnFallWait alone;
    REQUIRE(alone.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(alone.Death() == OwnFallDeath::None);
    REQUIRE(alone.Step(Fighting(), kOwnFallWaitSeconds) == OwnFallEnd::Die);
    REQUIRE(alone.Death() == OwnFallDeath::NobodyCame);

    OwnFallWait capped;
    REQUIRE(capped.Step(Fighting(true), 0.0) == OwnFallEnd::None);
    REQUIRE(capped.Step(Fighting(true), kOwnFallMaxSeconds) == OwnFallEnd::Die);
    REQUIRE(capped.Death() == OwnFallDeath::Cap);
    capped.Forget();
    REQUIRE(capped.Death() == OwnFallDeath::None);
}

TEST_CASE("how long the player waits for a helper is the balance's, not a fixed 20 s", "[ownfall]")
{
    OwnFallSeen fighting = Fighting();
    fighting.waitSeconds = 8.0;
    OwnFallWait shorter;
    REQUIRE(shorter.Step(fighting, 0.0) == OwnFallEnd::None);
    REQUIRE(shorter.Step(fighting, 7.5) == OwnFallEnd::None);
    REQUIRE(shorter.Step(fighting, 8.0) == OwnFallEnd::Die);
    REQUIRE(shorter.Death() == OwnFallDeath::NobodyCame);

    fighting.waitSeconds = 45.0;
    OwnFallWait longer;
    REQUIRE(longer.Step(fighting, 0.0) == OwnFallEnd::None);
    REQUIRE(longer.Step(fighting, kOwnFallWaitSeconds + 5.0) == OwnFallEnd::None);
    REQUIRE(longer.Step(fighting, 45.0) == OwnFallEnd::Die);
}

TEST_CASE("the wait does not run while the fight is being won", "[ownfall]")
{
    // Found reading the rule (2026-12-13): with the wait used up during the
    // calm, one look of fighting killed the player half a second before they
    // would have stood.
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), kOwnFallWaitSeconds - 2.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), kOwnFallWaitSeconds + 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Waited() == kOwnFallWaitSeconds - 2.0);
    // A blink of fighting: the calm begins again, and nobody dies of it.
    REQUIRE(wait.Step(Fighting(), kOwnFallWaitSeconds + 0.6) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), kOwnFallWaitSeconds + 1.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(Calm(), kOwnFallWaitSeconds + 1.0 + kOwnFallCalmSeconds) == OwnFallEnd::StandUp);

    // A calm nobody of ours stands through is no winning: the wait runs.
    OwnFallWait lost;
    REQUIRE(lost.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(lost.Step(Calm(false), 1.0) == OwnFallEnd::None);
    REQUIRE(lost.Step(Calm(false), kOwnFallWaitSeconds) == OwnFallEnd::Die);
}

TEST_CASE("the Revenge and Respawn handshake says nothing when it is not paired", "[ownfall]")
{
    RrHandshake rr;
    REQUIRE_FALSE(rr.Paired());
    REQUIRE(rr.Down(true) == RrStep::None);
    REQUIRE(rr.HandOff(1.0) == RrStep::None);
    REQUIRE(rr.Poll(true, 2.0) == RrStep::None);
    REQUIRE(rr.Up() == RrStep::None);
}

TEST_CASE("paired: a down is claimed once; a down that ended without a handoff clears and a new one claims again",
          "[ownfall]")
{
    RrHandshake rr;
    rr.Paired(true);
    REQUIRE(rr.Paired());
    REQUIRE_FALSE(rr.Claimed());
    REQUIRE(rr.Down(true) == RrStep::Claim);
    REQUIRE(rr.Claimed());
    REQUIRE(rr.Down(true) == RrStep::None);
    REQUIRE(rr.Down(false) == RrStep::Clear);
    REQUIRE_FALSE(rr.Claimed());
    REQUIRE(rr.Down(true) == RrStep::Claim);
    REQUIRE(rr.Claimed());
}

TEST_CASE("a claimed down that ends without a defeat is cleared once", "[ownfall]")
{
    RrHandshake rr;
    rr.Paired(true);
    REQUIRE(rr.Down(true) == RrStep::Claim);
    REQUIRE(rr.Down(false) == RrStep::Clear);
    REQUIRE(rr.Down(false) == RrStep::None);
}

TEST_CASE("handoff: Revenge and Respawn takes the defeat, and everything is cleared when the player is up",
          "[ownfall]")
{
    RrHandshake rr;
    rr.Paired(true);
    REQUIRE(rr.Down(true) == RrStep::Claim);
    REQUIRE(rr.Claimed());
    REQUIRE(rr.HandOff(10.0) == RrStep::HandOff);
    REQUIRE_FALSE(rr.Claimed());
    REQUIRE(rr.HandOff(10.5) == RrStep::None);
    REQUIRE(rr.Poll(false, 11.0) == RrStep::None);
    REQUIRE(rr.Poll(true, 11.2) == RrStep::Taken);
    REQUIRE(rr.Poll(true, 11.3) == RrStep::None);
    REQUIRE(rr.Poll(false, 30.0) == RrStep::None);
    REQUIRE(rr.Up() == RrStep::Clear);
    REQUIRE(rr.Up() == RrStep::None);
}

TEST_CASE("handoff: no answer in time makes the fall a death as before, once", "[ownfall]")
{
    RrHandshake rr;
    rr.Paired(true);
    const double deadline = 10.0 + RrHandshake::kTakenWaitSeconds;
    REQUIRE(rr.Down(true) == RrStep::Claim);
    REQUIRE(rr.HandOff(10.0) == RrStep::HandOff);
    REQUIRE(rr.Poll(false, deadline - 0.01) == RrStep::None);
    REQUIRE(rr.Poll(false, deadline) == RrStep::KillFallback);
    REQUIRE(rr.Poll(false, deadline + 1.0) == RrStep::None);
    REQUIRE(rr.Poll(true, deadline + 2.0) == RrStep::None);
    REQUIRE(rr.Up() == RrStep::None);
}

TEST_CASE("a handoff without a prior claim still hands off, and up clears it", "[ownfall]")
{
    RrHandshake rr;
    rr.Paired(true);
    REQUIRE(rr.HandOff(1.0) == RrStep::HandOff);
    REQUIRE(rr.Up() == RrStep::Clear);
}

TEST_CASE("up after a claim only clears; up when idle says nothing", "[ownfall]")
{
    RrHandshake rr;
    rr.Paired(true);
    REQUIRE(rr.Up() == RrStep::None);
    REQUIRE(rr.Down(true) == RrStep::Claim);
    REQUIRE(rr.Up() == RrStep::Clear);
    REQUIRE(rr.Up() == RrStep::None);
}

TEST_CASE("a calm with only a bystander standing is no win while foes of the fall live", "[ownfall]")
{
    // Reported by Revenge and Respawn's author (2026-12-17): the one follower
    // stood 1659 away and never fought; the bandits left the downed player
    // be, and the player stood up as having won among them.
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(CalmByStander(3), 2.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(CalmByStander(3), 2.0 + kOwnFallCalmSeconds + 1.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(CalmByStander(3), kOwnFallWaitSeconds) == OwnFallEnd::Die);
    REQUIRE(wait.Death() == OwnFallDeath::NobodyCame);

}

TEST_CASE("every foe of the fall dead is a win with any follower standing by, whoever killed them", "[ownfall]")
{
    // Guards or a dog finished the fight, or it was over by the first look
    // (struck down by its last blow): won all the same.
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(CalmByStander(0), 2.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(CalmByStander(0), 2.0 + kOwnFallCalmSeconds) == OwnFallEnd::StandUp);

    // But somebody of ours has to stand by them.
    OwnFallSeen nobodyNear = CalmByStander(0);
    nobodyNear.followerStanding = false;
    OwnFallWait alone;
    REQUIRE(alone.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(alone.Step(nobodyNear, 2.0) == OwnFallEnd::None);
    REQUIRE(alone.Step(nobodyNear, 2.0 + kOwnFallCalmSeconds + 1.0) == OwnFallEnd::None);
}

TEST_CASE("a follower who fought stands through the calm: a win, even with foes of the fall alive", "[ownfall]")
{
    // The enemies fled or lost interest after a fight the party took part
    // in: as before.
    OwnFallSeen calm = CalmByStander(2);
    calm.fighterStanding = true;
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(calm, 2.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(calm, 2.0 + kOwnFallCalmSeconds) == OwnFallEnd::StandUp);
}

TEST_CASE("nobody of ours on their feet near or in the fight, nobody on the way: death in a moment", "[ownfall]")
{
    // Reported by Revenge and Respawn's author (2026-12-17): with no follower
    // there the player lay the whole wait, 60 s at a wait of 60.
    OwnFallSeen alone = Fighting();
    alone.followerStanding = false;
    alone.fighterStanding = false;
    alone.nobodyToCome = true;
    alone.waitSeconds = 60.0;
    OwnFallWait wait;
    REQUIRE(wait.Step(alone, 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(alone, kOwnFallWipeSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(wait.Step(alone, kOwnFallWipeSeconds) == OwnFallEnd::Die);
    REQUIRE(wait.Death() == OwnFallDeath::NobodyLeft);

    // One who comes back within the moment starts it over.
    OwnFallWait back;
    REQUIRE(back.Step(alone, 0.0) == OwnFallEnd::None);
    REQUIRE(back.Step(Fighting(), kOwnFallWipeSeconds - 0.5) == OwnFallEnd::None);
    REQUIRE(back.Step(alone, kOwnFallWipeSeconds) == OwnFallEnd::None);
    REQUIRE(back.Step(alone, 2.0 * kOwnFallWipeSeconds - 0.5) == OwnFallEnd::None);

    // A helper by them holds it off, whatever else is read.
    OwnFallSeen helped = alone;
    helped.helped = true;
    OwnFallWait held;
    REQUIRE(held.Step(helped, 0.0) == OwnFallEnd::None);
    REQUIRE(held.Step(helped, kOwnFallWipeSeconds + 1.0) == OwnFallEnd::None);

    // No fight in it at all: the reason stays "no fight", after its own moment.
    OwnFallSeen trap = alone;
    trap.partyFighting = false;
    OwnFallWait fall;
    REQUIRE(fall.Step(trap, 0.0) == OwnFallEnd::None);
    REQUIRE(fall.Step(trap, kOwnFallWipeSeconds + 0.5) == OwnFallEnd::None);
    REQUIRE(fall.Step(trap, kOwnFallNoFightSeconds) == OwnFallEnd::Die);
    REQUIRE(fall.Death() == OwnFallDeath::NoFight);
}

TEST_CASE("foes of the fall who die during the calm make it a win then", "[ownfall]")
{
    // The calm began with them alive and a bystander standing: no win yet.
    // Guards finish them later in the calm: won from that moment.
    OwnFallWait wait;
    REQUIRE(wait.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(CalmByStander(3), 2.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(CalmByStander(3), 4.0) == OwnFallEnd::None);
    REQUIRE(wait.Step(CalmByStander(0), 6.0) == OwnFallEnd::StandUp);

    // A follower who fought and was down when the calm began, stood up by
    // the engine during it, is no winner; one standing all through is.
    OwnFallSeen fighterDown = Calm(true);
    fighterDown.fighterStanding = false;
    fighterDown.foesLeft = 2;
    OwnFallWait late;
    REQUIRE(late.Step(Fighting(), 0.0) == OwnFallEnd::None);
    REQUIRE(late.Step(fighterDown, 2.0) == OwnFallEnd::None);
    OwnFallSeen fighterUp = fighterDown;
    fighterUp.fighterStanding = true;
    REQUIRE(late.Step(fighterUp, 4.0) == OwnFallEnd::None);
    REQUIRE(late.Step(fighterUp, 2.0 + kOwnFallCalmSeconds + 2.0) == OwnFallEnd::None);
}
