// Our own code, first written in our fork of Follower Tactics (branch helpup-prompt).
#include "core/HelpUp.h"

#include "core/Approach.h"

#include <algorithm>
#include <cmath>

namespace fhu
{

HelpUpStyle HelpUpStyle::Clamped() const noexcept
{
    HelpUpStyle s = *this;
    s.reach = std::clamp(s.reach, kReachMin, kReachMax);
    s.holdSeconds = std::clamp(s.holdSeconds, kHoldMin, kHoldMax);
    s.maxSeconds = std::clamp(s.maxSeconds, kMaxMin, kMaxMax);
    s.staminaCost = std::clamp(s.staminaCost, kCostMin, kCostMax);
    s.raiseHealth = std::clamp(s.raiseHealth, kRaiseMin, kRaiseMax);
    s.restSeconds = std::clamp(s.restSeconds, kRestMin, kRestMax);
    s.bailHealth = std::clamp(s.bailHealth, kBailMin, kBailMax);
    s.shield = std::clamp(s.shield, kShieldMin, kShieldMax);
    return s;
}

HelpUpStyle StyleOf(const Settings &settings) noexcept
{
    HelpUpStyle style;
    style.holdSeconds = settings.holdSeconds;
    style.raiseHealth = settings.raiseHealthPercent / 100.0f;
    style.staminaCost = settings.staminaCostPercent / 100.0f;
    style.shield = settings.coverPercent / 100.0f;
    style.bailHealth = settings.retreatHealthPercent / 100.0f;
    style.restSeconds = settings.restSeconds;
    return style.Clamped();
}

const char *ToString(HelpUpEnd end) noexcept
{
    switch (end)
    {
    case HelpUpEnd::None:
        return "helping up";
    case HelpUpEnd::Raised:
        return "raised";
    case HelpUpEnd::AlreadyUp:
        return "already up";
    case HelpUpEnd::TargetGone:
        return "the fallen is gone";
    case HelpUpEnd::HelperDown:
        return "the helper is down";
    case HelpUpEnd::Timeout:
        return "no moment by them in the time allowed";
    case HelpUpEnd::Unreached:
        return "could not get to them";
    case HelpUpEnd::HelperHurt:
        return "the helper is too hurt to go on";
    case HelpUpEnd::CombatOver:
        return "the fight is over";
    case HelpUpEnd::Abandoned:
        return "abandoned";
    case HelpUpEnd::WalkedAway:
        return "walked away";
    case HelpUpEnd::Strayed:
        return "pulled out of reach";
    case HelpUpEnd::CalledAway:
        return "called to the fallen player";
    case HelpUpEnd::MadeWay:
        return "made way for the player";
    }
    return "?";
}

bool RestsAfter(HelpUpEnd end) noexcept
{
    return end == HelpUpEnd::Timeout || end == HelpUpEnd::Unreached || end == HelpUpEnd::HelperHurt ||
           end == HelpUpEnd::Strayed;
}

HelpUpState BeginHelpUp(double now, const HelpUpStyle &style, float distance, bool run, double maxWalkSeconds,
                        double held) noexcept
{
    HelpUpState state;
    state.startedAt = now;
    state.held = (std::max)(0.0, held);
    state.deadline = now + (std::max)(style.maxSeconds, style.holdSeconds);
    state.lastStepAt = now;
    if (run && distance > style.reach)
    {
        state.walking = true;
        state.walk = BeginApproach(now, distance, maxWalkSeconds);
    }
    return state;
}

HelpUpEnd AdvanceHelpUp(HelpUpState &state, const HelpUpSeen &seen, double now, const HelpUpStyle &style) noexcept
{
    if (!seen.helperAble)
        return HelpUpEnd::HelperDown;
    if (!seen.targetPresent)
        return HelpUpEnd::TargetGone;
    if (!seen.targetDown)
        return HelpUpEnd::AlreadyUp;
    // Not worth going down for, by them or on the way. A reading that is no
    // number is no reason to let go.
    if (seen.helperHealthShare < style.bailHealth)
        return HelpUpEnd::HelperHurt;

    // Running over: a give's walk, ended on arrival within reach, when the
    // moment by them begins -- its own time allowed counted from there.
    if (state.walking)
    {
        ApproachSeen walking;
        walking.distance = seen.distance;
        walking.giverInCombat = seen.helperInCombat;
        walking.giverKnocked = seen.helperKnocked;
        switch (AdvanceApproach(state.walk, walking, now, style.reach))
        {
        case ApproachEnd::None:
            return HelpUpEnd::None;
        case ApproachEnd::Arrived:
            state.walking = false;
            state.clear = true;
            state.inReach = true;
            state.deadline = now + (std::max)(style.maxSeconds, style.holdSeconds);
            state.lastStepAt = now;
            state.outOfCombatSince = -1.0;
            return HelpUpEnd::None;
        case ApproachEnd::CombatOver:
            return HelpUpEnd::CombatOver;
        default:
            return HelpUpEnd::Unreached;
        }
    }

    // The engine says "out of combat" for a moment and back again; the
    // attempt outlasts a blink of it, as a walk does.
    if (seen.helperInCombat)
        state.outOfCombatSince = -1.0;
    else if (state.outOfCombatSince < 0.0)
        state.outOfCombatSince = now;
    else if (now - state.outOfCombatSince >= kCombatGraceSeconds)
        return HelpUpEnd::CombatOver;

    // By them and on their feet: the time since the last step is theirs.
    // Knocked about, or pushed out of reach: nothing is added and nothing is
    // lost, counted once per break by what broke it. (Until 2026-12-11 a
    // break began the moment again from nothing, and a helper knocked two or
    // three times in a few seconds never got there.)
    // Out of reach on their feet for a while, the helper is one no more. The
    // player walks where they like and has walked off; a follower was pulled
    // away by the fight, and another may come in their place (seen 2026-12-13:
    // Lydia pulled from the fallen player, 18 s of nobody coming). Only after
    // a while -- a blow throws one back a step, often between two looks (seen
    // the same day: 2.5 s held by Lydia lost to a troll's blow) -- and the
    // time knocked about is not counted.
    if (!(seen.distance > style.reach))
        state.awayFor = 0.0;
    else if (!seen.helperKnocked)
        state.awayFor += (std::max)(0.0, now - state.lastStepAt);
    if (state.awayFor + 1e-9 >= (seen.helperLeavesWhenAway ? kWalkAwaySeconds : kStraySeconds))
        return seen.helperLeavesWhenAway ? HelpUpEnd::WalkedAway : HelpUpEnd::Strayed;
    const bool clear = !seen.helperKnocked && !(seen.distance > style.reach);
    if (clear)
        state.held += (std::max)(0.0, now - state.lastStepAt);
    else if (state.clear)
        ++(seen.helperKnocked ? state.knocks : state.strays);
    state.clear = clear;
    state.inReach = !(seen.distance > style.reach);
    state.lastStepAt = now;
    // The hair's breadth is for sums of half seconds that are not quite one.
    if (state.held + 1e-9 < style.holdSeconds)
        EmptyRing(state);
    else
    {
        if (!RingFull(state))
        {
            state.fullSince = now;
            // The wait has a clock of its own: an attempt whose ring filled
            // late is not cut short in it.
            if (seen.fullWaits)
                state.deadline = (std::max)(state.deadline, now + kFullWaitSeconds + kFullGraceSeconds);
        }
        state.waited = state.waited || seen.fullWaits;
        if (clear && !(seen.fullWaits && now - state.fullSince + 1e-9 < kFullWaitSeconds))
            return HelpUpEnd::Raised;
    }

    if (now >= state.deadline)
        return HelpUpEnd::Timeout;
    return HelpUpEnd::None;
}

bool FullRingRaises(const HelpUpState &state, const HelpUpSeen &seen, HelpUpEnd end) noexcept
{
    if (!RingFull(state) || !state.waited || seen.pairedByAnother || !seen.targetPresent || !seen.targetDown)
        return false;
    return end == HelpUpEnd::WalkedAway || end == HelpUpEnd::Strayed || end == HelpUpEnd::HelperDown ||
           end == HelpUpEnd::HelperHurt || end == HelpUpEnd::Timeout;
}

float HelpUpProgress(const HelpUpState &state, double now, const HelpUpStyle &style) noexcept
{
    if (style.holdSeconds <= 0.0)
        return state.walking ? 0.0f : 1.0f;
    // What has added up, and while the last step was a clear one what has
    // passed since it; while it is broken, or the helper still on the way,
    // the ring waits where it is.
    const double sinceStep = state.clear && !state.walking ? (std::max)(0.0, now - state.lastStepAt) : 0.0;
    return static_cast<float>(std::clamp((state.held + sinceStep) / style.holdSeconds, 0.0, 1.0));
}

float HelpUpFillRate(const HelpUpState &state, const HelpUpStyle &style) noexcept
{
    if (state.walking || !state.clear || style.holdSeconds <= 0.0)
        return 0.0f;
    return static_cast<float>(1.0 / style.holdSeconds);
}

float HoldRadius(bool walking, float reach) noexcept
{
    if (walking)
        return kWayRadius;
    return std::clamp(reach - kFightRadiusInside, kWayRadius, kFightRadius);
}

float ShieldRefund(float before, float now, float share) noexcept
{
    if (!std::isfinite(before) || !std::isfinite(now))
        return 0.0f;
    const float lost = before - now;
    if (!(lost > 0.0f))
        return 0.0f;
    return lost * std::clamp(share, 0.0f, 1.0f);
}

float BleedoutThreshold(bool overridden, float overrideHealth, float defaultShare, float maxHealth) noexcept
{
    if (overridden)
        return (std::max)(0.0f, overrideHealth);
    return (std::max)(0.0f, defaultShare) * (std::max)(0.0f, maxHealth);
}

float RaiseAmount(float currentHealth, float maxHealth, float threshold, float share) noexcept
{
    if (maxHealth <= 0.0f)
        return 0.0f;
    // A point over the threshold: standing them up wants health at or above
    // it, and a share that rounds just under would leave them down.
    const float target = (std::min)(maxHealth, (std::max)((std::max)(0.0f, share) * maxHealth, threshold + 1.0f));
    // A point at the least: it is the restoring that stands them up.
    return (std::max)(kRaiseNudge, target - currentHealth);
}

} // namespace fhu
