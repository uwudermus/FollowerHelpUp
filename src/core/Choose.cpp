#include "core/Choose.h"

#include <algorithm>
#include <cstddef>
#include <tuple>
#include <utility>

namespace fhu
{

const char *ToString(NoHelp why) noexcept
{
    switch (why)
    {
    case NoHelp::None:
        return "can help";
    case NoHelp::Self:
        return "is the one down";
    case NoHelp::Down:
        return "is down too";
    case NoHelp::GettingUp:
        return "is in the animation of a raise";
    case NoHelp::NotInFight:
        return "is not in the fight";
    case NoHelp::Busy:
        return "is helping someone else";
    case NoHelp::Resting:
        return "is resting after an attempt given up";
    case NoHelp::SwitchedOff:
        return "has a run distance of 0";
    case NoHelp::Hurt:
        return "is too hurt";
    case NoHelp::Tired:
        return "has not the stamina";
    case NoHelp::NoDistance:
        return "is nowhere to be measured from";
    case NoHelp::TooFar:
        return "is too far";
    case NoHelp::CannotBeDrawn:
        return "is not by them, and followers cannot be drawn here";
    }
    return "?";
}

NoHelp WhyNoHelp(const HelperSeen &helper, std::size_t fallenIndex, ActorId fallenId, float holdReach,
                 bool fallenFirst) noexcept
{
    if (helper.id == fallenId)
        return NoHelp::Self;
    if (!helper.able)
        return NoHelp::Down;
    if (helper.inRaise)
        return NoHelp::GettingUp;
    if (!helper.inCombat && !(fallenFirst && helper.foughtThisFall))
        return NoHelp::NotInFight;
    if (helper.busy)
        return NoHelp::Busy;
    // To the player down they go resting or not, with the stamina or
    // without: their fall is the game over, and a follower standing by who
    // does not come reads as broken (the user, 2026-12-13). They pay what
    // stamina they have.
    if (helper.resting && !fallenFirst)
        return NoHelp::Resting;
    if (!(helper.runDistance > 0.0f))
        return NoHelp::SwitchedOff;
    if (helper.healthShare < helper.minHealthShare)
        return NoHelp::Hurt;
    if (!(helper.stamina >= helper.staminaCost) && !fallenFirst)
        return NoHelp::Tired;
    if (fallenIndex >= helper.distanceTo.size())
        return NoHelp::NoDistance;
    const float distance = helper.distanceTo[fallenIndex];
    // Written this way round so that a distance that is not a number is no
    // pair: it must not reach the sort in ChooseHelpers.
    if (!(distance >= 0.0f))
        return NoHelp::NoDistance;
    if (!(distance <= helper.runDistance))
        return NoHelp::TooFar;
    if (distance > holdReach && !helper.canRun)
        return NoHelp::CannotBeDrawn;
    return NoHelp::None;
}

std::vector<Pairing> ChooseHelpers(std::span<const FallenSeen> fallen, std::span<const HelperSeen> helpers,
                                   float holdReach)
{
    // Every pair that could be begun: whether its fallen goes first, and
    // whether its helper is the one whose attempt for that fallen last came
    // to nothing -- another goes before them, so that one who cannot get
    // there does not keep everyone else from trying.
    struct Possible
    {
        bool first;
        std::ptrdiff_t failures; // how many of their attempts for that fallen came to nothing
        bool failed;
        Pairing pair;
    };
    std::vector<Possible> possible;
    for (const HelperSeen &helper : helpers)
        for (std::size_t i = 0; i < fallen.size(); ++i)
        {
            const FallenSeen &one = fallen[i];
            // The hair's breadth is for sums of half seconds that are not quite one.
            if (one.raisedThisFight || one.justRaised || one.beingHelped ||
                one.downFor + 1e-9 < kHelpDelaySeconds)
                continue;
            if (WhyNoHelp(helper, i, one.id, holdReach, one.first) == NoHelp::None)
                possible.push_back({one.first, std::ranges::count(one.failures, helper.id),
                                    one.lastFailed != 0 && one.lastFailed == helper.id,
                                    {helper.id, one.id, helper.distanceTo[i]}});
        }

    std::ranges::sort(possible, [](const Possible &x, const Possible &y) {
        const Pairing &a = x.pair, &b = y.pair;
        return std::tie(y.first, x.failures, x.failed, a.distance, a.helper, a.fallen) <
               std::tie(x.first, y.failures, y.failed, b.distance, b.helper, b.fallen);
    });

    // The player's pairs first, in each the helper who failed them fewest
    // times, then not last, then the nearest; each side is promised once.
    std::vector<Pairing> chosen;
    for (const Possible &one : possible)
    {
        const Pairing &pair = one.pair;
        const bool taken = std::ranges::any_of(
            chosen, [&](const Pairing &c) { return c.helper == pair.helper || c.fallen == pair.fallen; });
        if (!taken)
            chosen.push_back(pair);
    }
    return chosen;
}

ActorId CallOffForPlayer(const FallenSeen &player, bool playerHasHelper,
                         std::span<const BusyHelperSeen> busy) noexcept
{
    // The hair's breadth is for sums of half seconds that are not quite one.
    if (!player.first || player.raisedThisFight || player.justRaised || playerHasHelper ||
        player.downFor + 1e-9 < kHelpDelaySeconds)
        return 0;
    const BusyHelperSeen *nearest = nullptr;
    for (const BusyHelperSeen &one : busy)
    {
        if (one.ifFree != NoHelp::None || !(one.holdLeft > kFinishFirstSeconds))
            continue;
        if (!nearest || one.distanceToPlayer < nearest->distanceToPlayer ||
            (one.distanceToPlayer == nearest->distanceToPlayer && one.id < nearest->id))
            nearest = &one;
    }
    return nearest ? nearest->id : 0;
}

ActorId PlayerTakesOver(std::span<const RunToSeen> runs) noexcept
{
    const RunToSeen *nearest = nullptr;
    for (const RunToSeen &one : runs)
    {
        // The hair's breadth is for sums of half seconds that are not quite one.
        if (one.ifPlayer != NoHelp::None || one.besideFor + 1e-9 < kTakeOverSeconds)
            continue;
        if (!nearest || one.distance < nearest->distance ||
            (one.distance == nearest->distance && one.fallen < nearest->fallen))
            nearest = &one;
    }
    return nearest ? nearest->fallen : 0;
}

} // namespace fhu
