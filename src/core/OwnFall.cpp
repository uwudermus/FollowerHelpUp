#include "core/OwnFall.h"

namespace fhu
{

bool OwnFallOn(bool switchOn, bool defeatMod, bool brawl, bool beast) noexcept
{
    return switchOn && !defeatMod && !brawl && !beast;
}

OwnFallEnd OwnFallWait::Step(const OwnFallSeen &seen, double now) noexcept
{
    if (!seen.down)
    {
        Forget();
        return OwnFallEnd::None;
    }
    if (downSince_ < 0.0)
    {
        downSince_ = now;
        lastAt_ = now;
        fought_ = seen.foughtAtFall;
    }
    // Held against the wait: the time since the last look, when nobody was
    // helping them up then and the fight was not being won. A helper only on
    // the way does not stop it -- one attempt after another that never
    // arrived held the end off to the cap (seen 2026-12-13, 84 s down).
    if (!lastHelped_)
        waited_ += now - lastAt_;
    lastAt_ = now;
    lastHelped_ = seen.helped;
    if (ended_)
        return OwnFallEnd::None;

    if (seen.partyFighting)
    {
        fought_ = true;
        calmSince_ = -1.0;
    }
    else if (calmSince_ < 0.0)
    {
        calmSince_ = now;
        calmStanding_ = seen.followerStanding;
        calmFighter_ = seen.fighterStanding;
    }
    // Someone has to have stood all through the calm: one the engine stands
    // up once it is over did not win it.
    if (!seen.partyFighting && !seen.followerStanding)
        calmStanding_ = false;
    if (!seen.partyFighting && !seen.fighterStanding)
        calmFighter_ = false;
    if (!seen.partyDown)
        partyDownSince_ = -1.0;
    else if (partyDownSince_ < 0.0)
        partyDownSince_ = now;
    if (!seen.nobodyToCome || seen.helped)
        aloneSince_ = -1.0;
    else if (aloneSince_ < 0.0)
        aloneSince_ = now;

    const double lain = now - downSince_;
    if (lain >= kOwnFallMaxSeconds)
        return Die(OwnFallDeath::Cap);
    // No fight as they fell and none since: a fall, a trap. Nobody helps out
    // of combat and nothing was won, so there is nothing to wait for.
    if (!fought_ && !seen.helped && lain >= kOwnFallNoFightSeconds)
        return Die(OwnFallDeath::NoFight);
    // Every follower in the fight down as well, for a moment: nobody is left
    // to come, and a follower the engine stands up later is no rescue.
    if (partyDownSince_ >= 0.0 && now - partyDownSince_ >= kOwnFallWipeSeconds)
        return Die(OwnFallDeath::PartyDown);
    // Nobody of ours near or in the fight, nobody on the way, for a moment: a
    // fight lost with nobody to come, not a wait. Not a fall or a trap,
    // whose reason is said above once its moment is up.
    if (fought_ && aloneSince_ >= 0.0 && now - aloneSince_ >= kOwnFallWipeSeconds)
        return Die(OwnFallDeath::NobodyLeft);
    // Won: there was a fight, it is over, and someone of ours stood as it
    // ended and stands still. Without the fight it was a fall or a trap; with
    // nobody standing as it ended the enemies merely left the fallen, and the
    // engine stands a follower up out of combat by itself -- all stay deadly.
    // Who won it: a follower who fought in it and stood all through the
    // calm, or -- with every foe of it dead or gone now, whoever saw to that
    // -- any follower who stood all through the calm. One who stood by and
    // never fought, with the foes alive, won nothing: the enemies merely left
    // the fallen be (reported by Revenge and Respawn's author, 2026-12-17).
    const bool won = fought_ && !seen.partyFighting &&
                     ((calmFighter_ && seen.fighterStanding) ||
                      (calmStanding_ && seen.followerStanding && seen.foesLeft == 0));
    // The calm of a fight being won is not waited through either: with the
    // wait used up in it, a blink of fighting killed at once.
    lastHelped_ = seen.helped || won;
    if (won && !stood_ && now - calmSince_ >= kOwnFallCalmSeconds)
    {
        stood_ = true;
        return OwnFallEnd::StandUp;
    }
    if (seen.helped || won || waited_ + 1e-9 < seen.waitSeconds)
        return OwnFallEnd::None;
    return Die(OwnFallDeath::NobodyCame);
}

OwnFallEnd OwnFallWait::Die(OwnFallDeath why) noexcept
{
    ended_ = true;
    death_ = why;
    return OwnFallEnd::Die;
}

double OwnFallWait::Since(double now) const noexcept
{
    return downSince_ < 0.0 ? 0.0 : now - downSince_;
}

void OwnFallWait::Forget() noexcept
{
    downSince_ = -1.0;
    calmSince_ = -1.0;
    fought_ = false;
    calmStanding_ = false;
    calmFighter_ = false;
    partyDownSince_ = -1.0;
    aloneSince_ = -1.0;
    waited_ = 0.0;
    lastAt_ = 0.0;
    lastHelped_ = false;
    death_ = OwnFallDeath::None;
    stood_ = false;
    ended_ = false;
}

RrStep RrHandshake::Down(bool down) noexcept
{
    if (!paired_)
        return RrStep::None;
    if (!down)
    {
        if (claimed_ && !handed_)
        {
            claimed_ = false;
            return RrStep::Clear;
        }
        return RrStep::None;
    }
    if (claimed_ || handed_)
        return RrStep::None;
    claimed_ = true;
    return RrStep::Claim;
}

RrStep RrHandshake::HandOff(double now) noexcept
{
    if (!paired_ || handed_)
        return RrStep::None;
    claimed_ = false;
    handed_ = true;
    settled_ = false;
    handedAt_ = now;
    return RrStep::HandOff;
}

RrStep RrHandshake::Poll(bool taken, double now) noexcept
{
    if (!paired_ || !handed_ || settled_)
        return RrStep::None;
    if (taken)
    {
        settled_ = true;
        return RrStep::Taken;
    }
    if (now - handedAt_ >= kTakenWaitSeconds)
    {
        settled_ = true;
        handed_ = false;
        return RrStep::KillFallback;
    }
    return RrStep::None;
}

RrStep RrHandshake::Up() noexcept
{
    const bool active = claimed_ || handed_;
    claimed_ = false;
    handed_ = false;
    settled_ = false;
    handedAt_ = 0.0;
    return paired_ && active ? RrStep::Clear : RrStep::None;
}

} // namespace fhu
