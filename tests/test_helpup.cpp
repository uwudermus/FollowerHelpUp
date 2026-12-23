// Our own code, first written in our fork of Follower Tactics (branch helpup-prompt).
// Help up: a follower raising one of the party from bleedout, within a step
// or two (core/HelpUp.h, core/Rule.h HelpUp). No Skyrim.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "core/HelpUp.h"

#include <limits>
#include <string>

using namespace fhu;

namespace
{

// The timings these tests were written against (1.5 s by them, 4 s in all),
// pinned so a change of the defaults does not move every number below.
constexpr HelpUpStyle kStyle = [] {
    HelpUpStyle s;
    s.holdSeconds = 1.5;
    s.maxSeconds = 4.0;
    return s;
}();

HelpUpSeen ByThem(float distance = 120.0f)
{
    HelpUpSeen seen;
    seen.distance = distance;
    return seen;
}

} // namespace


TEST_CASE("a raise needs a clear moment by them", "[helpup]")
{
    HelpUpState state = BeginHelpUp(10.0, kStyle);
    REQUIRE(state.deadline == 10.0 + kStyle.maxSeconds);

    REQUIRE(AdvanceHelpUp(state, ByThem(), 10.5, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 11.4, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 11.5, kStyle) == HelpUpEnd::Raised);
}

TEST_CASE("a knock or a step too far stops the moment where it is, and it goes on from there", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE(state.held == 1.0);

    HelpUpSeen knocked = ByThem();
    knocked.helperKnocked = true;
    REQUIRE(AdvanceHelpUp(state, knocked, 1.5, kStyle) == HelpUpEnd::None);
    // Nothing gained while knocked about, and nothing lost.
    REQUIRE(state.held == 1.0);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 1.75, kStyle) == HelpUpEnd::None);
    REQUIRE(state.held == 1.25);
    // 1.5 s by them in all, not 1.5 s since the knock.
    REQUIRE(AdvanceHelpUp(state, ByThem(), 2.0, kStyle) == HelpUpEnd::Raised);

    HelpUpState pushed = BeginHelpUp(0.0, kStyle);
    REQUIRE(AdvanceHelpUp(pushed, ByThem(kStyle.reach + 50.0f), 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE(pushed.held == 0.0);
    REQUIRE(AdvanceHelpUp(pushed, ByThem(), 2.0, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(pushed, ByThem(), 2.25, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(pushed, ByThem(), 2.5, kStyle) == HelpUpEnd::Raised);
}

TEST_CASE("under blows the moment still adds up to a raise", "[helpup]")
{
    // Seen in play 2026-12-11: knocked two or three times in six seconds, a
    // helper never had three seconds in one go, and the fallen lay a minute.
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    HelpUpSeen knocked = ByThem();
    knocked.helperKnocked = true;
    HelpUpEnd end = HelpUpEnd::None;
    // Knocked about every other half second. Half-second steps, counted
    // whole so the clock does not drift.
    int step = 0;
    for (; step <= 20 && end == HelpUpEnd::None; ++step)
        end = AdvanceHelpUp(state, step % 2 == 0 ? knocked : ByThem(), step * 0.5, kStyle);
    REQUIRE(end == HelpUpEnd::Raised);
    // Three clear half seconds: the steps at 0.5, 1.5 and 2.5.
    REQUIRE((step - 1) * 0.5 == 2.5);
    REQUIRE(state.knocks == 3);
}

TEST_CASE("an attempt that never gets a moment by them is given up at the limit, and rested after", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    HelpUpSeen knocked = ByThem();
    knocked.helperKnocked = true;
    HelpUpEnd end = HelpUpEnd::None;
    int step = 1;
    for (; step <= 40 && end == HelpUpEnd::None; ++step)
        end = AdvanceHelpUp(state, knocked, step * 0.5, kStyle);
    REQUIRE(end == HelpUpEnd::Timeout);
    REQUIRE((step - 1) * 0.5 == kStyle.maxSeconds);
    REQUIRE(RestsAfter(HelpUpEnd::Timeout));
}

TEST_CASE("a helper too hurt lets go, by them or on the way, and rests", "[helpup]")
{
    REQUIRE(HelpUpStyle{}.bailHealth == 0.25f);

    HelpUpState state = BeginHelpUp(0.0, kStyle);
    HelpUpSeen hurt = ByThem();
    hurt.helperHealthShare = 0.3f;
    REQUIRE(AdvanceHelpUp(state, hurt, 0.5, kStyle) == HelpUpEnd::None);
    // On the line itself: still at it.
    hurt.helperHealthShare = 0.25f;
    REQUIRE(AdvanceHelpUp(state, hurt, 0.75, kStyle) == HelpUpEnd::None);
    hurt.helperHealthShare = 0.2f;
    REQUIRE(AdvanceHelpUp(state, hurt, 1.0, kStyle) == HelpUpEnd::HelperHurt);

    HelpUpState running = BeginHelpUp(0.0, kStyle, 800.0f, true);
    HelpUpSeen onTheWay = ByThem(600.0f);
    onTheWay.helperHealthShare = 0.1f;
    REQUIRE(AdvanceHelpUp(running, onTheWay, 1.0, kStyle) == HelpUpEnd::HelperHurt);

    REQUIRE(RestsAfter(HelpUpEnd::HelperHurt));
    REQUIRE(std::string(ToString(HelpUpEnd::HelperHurt)) != "?");

    // A reading that is no number is no reason to let go.
    HelpUpState odd = BeginHelpUp(0.0, kStyle);
    HelpUpSeen unread = ByThem();
    unread.helperHealthShare = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(AdvanceHelpUp(odd, unread, 0.5, kStyle) == HelpUpEnd::None);
}

TEST_CASE("while they hold, half of what the helper loses is given back", "[helpup]")
{
    REQUIRE(HelpUpStyle{}.shield == 0.5f);
    REQUIRE(ShieldRefund(100.0f, 60.0f, 0.5f) == Catch::Approx(20.0));
    REQUIRE(ShieldRefund(100.0f, 100.0f, 0.5f) == 0.0f);
    // Healed in between: nothing to give back, and nothing taken.
    REQUIRE(ShieldRefund(60.0f, 100.0f, 0.5f) == 0.0f);
    REQUIRE(ShieldRefund(100.0f, 60.0f, 0.0f) == 0.0f);
    // All of it at the most.
    REQUIRE(ShieldRefund(100.0f, 60.0f, 3.0f) == Catch::Approx(40.0));
    // Below nothing (a blow that took them past it) counts from where they are.
    REQUIRE(ShieldRefund(30.0f, -20.0f, 0.5f) == Catch::Approx(25.0));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(ShieldRefund(nan, 60.0f, 0.5f) == 0.0f);
    REQUIRE(ShieldRefund(100.0f, nan, 0.5f) == 0.0f);
}

TEST_CASE("an attempt with nothing left to do ends at once, without a rest", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);

    HelpUpSeen up = ByThem();
    up.targetDown = false;
    REQUIRE(AdvanceHelpUp(state, up, 0.5, kStyle) == HelpUpEnd::AlreadyUp);

    HelpUpSeen gone = ByThem();
    gone.targetPresent = false;
    REQUIRE(AdvanceHelpUp(state, gone, 0.5, kStyle) == HelpUpEnd::TargetGone);

    HelpUpSeen helperDown = ByThem();
    helperDown.helperAble = false;
    REQUIRE(AdvanceHelpUp(state, helperDown, 0.5, kStyle) == HelpUpEnd::HelperDown);

    for (const auto end : {HelpUpEnd::Raised, HelpUpEnd::AlreadyUp, HelpUpEnd::TargetGone, HelpUpEnd::HelperDown,
                           HelpUpEnd::CombatOver, HelpUpEnd::Abandoned})
        REQUIRE_FALSE(RestsAfter(end));
    for (const auto end : {HelpUpEnd::None, HelpUpEnd::Raised, HelpUpEnd::AlreadyUp, HelpUpEnd::TargetGone,
                           HelpUpEnd::HelperDown, HelpUpEnd::Timeout, HelpUpEnd::CombatOver, HelpUpEnd::Abandoned,
                           HelpUpEnd::WalkedAway})
        REQUIRE(std::string(ToString(end)) != "?");
}

TEST_CASE("a blink out of the fight does not end an attempt; the fight ending does", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    HelpUpSeen out = ByThem(kStyle.reach + 50.0f);
    out.helperInCombat = false;
    REQUIRE(AdvanceHelpUp(state, out, 0.2, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, out, 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, out, 1.8, kStyle) == HelpUpEnd::CombatOver);
}

TEST_CASE("the one raised stands with 30% of their health, and at least the engine's threshold", "[helpup]")
{
    // The game's share: 15 % of 200 is 30; a NPC's own value wins.
    REQUIRE(BleedoutThreshold(false, 0.0f, 0.15f, 200.0f) == Catch::Approx(30.0));
    REQUIRE(BleedoutThreshold(true, 50.0f, 0.15f, 200.0f) == Catch::Approx(50.0));

    // From nothing to 30 % of 200: 60.
    REQUIRE(RaiseAmount(0.0f, 200.0f, 30.0f, 0.30f) == Catch::Approx(60.0));
    // Partway there: only the rest.
    REQUIRE(RaiseAmount(25.0f, 200.0f, 30.0f, 0.30f) == Catch::Approx(35.0));
    // There already, and down all the same (seen in play 2026-12-11: a raise
    // of +0 left them lying): the engine stands someone up when health is
    // restored to them, not when it is merely there, so a point is restored
    // whatever they have. Never a heal worth the name.
    REQUIRE(kRaiseNudge == 1.0f);
    REQUIRE(RaiseAmount(70.0f, 200.0f, 30.0f, 0.30f) == Catch::Approx(1.0));
    REQUIRE(RaiseAmount(60.0f, 200.0f, 30.0f, 0.30f) == Catch::Approx(1.0));
    REQUIRE(RaiseAmount(59.5f, 200.0f, 30.0f, 0.30f) == Catch::Approx(1.0));
    REQUIRE(RaiseAmount(200.0f, 200.0f, 30.0f, 0.30f) == Catch::Approx(1.0));
    // A record's threshold above the share: a point over it, so they stand.
    REQUIRE(RaiseAmount(0.0f, 200.0f, 100.0f, 0.30f) == Catch::Approx(101.0));
    // Never past the top.
    REQUIRE(RaiseAmount(0.0f, 20.0f, 30.0f, 0.30f) == Catch::Approx(20.0));
    REQUIRE(RaiseAmount(0.0f, 0.0f, 30.0f, 0.30f) == Catch::Approx(0.0));
}

TEST_CASE("the help up tuning is held to its ranges", "[helpup]")
{
    HelpUpStyle wild;
    wild.reach = 5000.0f;
    wild.holdSeconds = -1.0;
    wild.staminaCost = 3.0f;
    wild.raiseHealth = -0.2f;
    const HelpUpStyle held = wild.Clamped();
    REQUIRE(held.reach == HelpUpStyle::kReachMax);
    REQUIRE(held.holdSeconds == HelpUpStyle::kHoldMin);
    REQUIRE(held.staminaCost == HelpUpStyle::kCostMax);
    REQUIRE(held.raiseHealth == HelpUpStyle::kRaiseMin);
    wild.maxSeconds = 500.0;
    wild.bailHealth = 2.0f;
    wild.shield = -1.0f;
    const HelpUpStyle more = wild.Clamped();
    REQUIRE(more.maxSeconds == HelpUpStyle::kMaxMax);
    REQUIRE(more.bailHealth == HelpUpStyle::kBailMax);
    REQUIRE(more.shield == HelpUpStyle::kShieldMin);
    REQUIRE(HelpUpStyle{}.Clamped() == HelpUpStyle{});
}

TEST_CASE("running over, the moment by them begins on arrival", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle, 800.0f, true);
    REQUIRE(state.walking);
    // Closing in: still walking, whatever the moment's clock would say.
    REQUIRE(AdvanceHelpUp(state, ByThem(600.0f), 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, ByThem(400.0f), 2.0, kStyle) == HelpUpEnd::None);
    REQUIRE(state.walking);
    // Within reach: the walk is over and the moment starts here.
    REQUIRE(AdvanceHelpUp(state, ByThem(150.0f), 3.0, kStyle) == HelpUpEnd::None);
    REQUIRE_FALSE(state.walking);
    REQUIRE(state.deadline == 3.0 + kStyle.maxSeconds);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 4.4, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 4.6, kStyle) == HelpUpEnd::Raised);
}

TEST_CASE("a run that gets no closer is given up, and rested after", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle, 800.0f, true);
    HelpUpEnd end = HelpUpEnd::None;
    int step = 0;
    for (; step <= 40 && end == HelpUpEnd::None; ++step)
        end = AdvanceHelpUp(state, ByThem(790.0f), step * 0.5, kStyle);
    const double t = step * 0.5;
    REQUIRE(end == HelpUpEnd::Unreached);
    REQUIRE(t - 0.5 <= kStallSeconds + 0.5);
    REQUIRE(RestsAfter(HelpUpEnd::Unreached));
    REQUIRE(std::string(ToString(HelpUpEnd::Unreached)) != "?");

    // The fallen up on the way: over at once, without a rest.
    HelpUpState up = BeginHelpUp(0.0, kStyle, 800.0f, true);
    HelpUpSeen stood = ByThem(600.0f);
    stood.targetDown = false;
    REQUIRE(AdvanceHelpUp(up, stood, 1.0, kStyle) == HelpUpEnd::AlreadyUp);
}

TEST_CASE("help up, or a run begun within reach, walks nowhere", "[helpup]")
{
    REQUIRE_FALSE(BeginHelpUp(0.0, kStyle, 800.0f, false).walking);
    REQUIRE_FALSE(BeginHelpUp(0.0, kStyle, 150.0f, true).walking);
}

TEST_CASE("what broke the moment is counted once per break", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    HelpUpSeen knocked = ByThem();
    knocked.helperKnocked = true;
    // A knock lasting three ticks is one.
    REQUIRE(AdvanceHelpUp(state, knocked, 0.5, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, knocked, 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, knocked, 1.5, kStyle) == HelpUpEnd::None);
    REQUIRE(state.knocks == 1);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 2.0, kStyle) == HelpUpEnd::None);
    // Then a step out of reach, and another knock after a clear tick.
    REQUIRE(AdvanceHelpUp(state, ByThem(kStyle.reach + 10.0f), 2.5, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 3.0, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, knocked, 3.5, kStyle) == HelpUpEnd::None);
    REQUIRE(state.knocks == 2);
    REQUIRE(state.strays == 1);
}

TEST_CASE("the ring over the fallen fills with the time by them, and waits while it is broken", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    REQUIRE(HelpUpProgress(state, 0.0, kStyle) == 0.0f);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 0.75, kStyle) == HelpUpEnd::None);
    REQUIRE(HelpUpProgress(state, 0.75, kStyle) == Catch::Approx(0.5f));

    // A knock stops it where it is, and it fills on from there.
    HelpUpSeen knocked = ByThem();
    knocked.helperKnocked = true;
    REQUIRE(AdvanceHelpUp(state, knocked, 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE(HelpUpProgress(state, 1.0, kStyle) == Catch::Approx(0.5f));
    REQUIRE(HelpUpProgress(state, 1.4, kStyle) == Catch::Approx(0.5f));
    REQUIRE(AdvanceHelpUp(state, ByThem(), 1.25, kStyle) == HelpUpEnd::None);
    REQUIRE(HelpUpProgress(state, 1.25, kStyle) == Catch::Approx(1.0f / 1.5f));

    // Never past full, and full at once for a moment of no length.
    REQUIRE(HelpUpProgress(state, 9.0, kStyle) == 1.0f);
    HelpUpStyle instant = kStyle;
    instant.holdSeconds = 0.0;
    REQUIRE(HelpUpProgress(state, 1.5, instant) == 1.0f);
}

TEST_CASE("running over, the ring stays empty until they arrive", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle, 800.0f, true);
    REQUIRE(AdvanceHelpUp(state, ByThem(600.0f), 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE(HelpUpProgress(state, 1.0, kStyle) == 0.0f);
    REQUIRE(AdvanceHelpUp(state, ByThem(150.0f), 2.0, kStyle) == HelpUpEnd::None);
    REQUIRE(HelpUpProgress(state, 2.0, kStyle) == 0.0f);
    REQUIRE(HelpUpProgress(state, 2.75, kStyle) == Catch::Approx(0.5f));
}

TEST_CASE("a help up by default is 3 s by them, with 20 s to get them", "[helpup]")
{
    constexpr HelpUpStyle defaults{};
    REQUIRE(defaults.holdSeconds == 3.0);
    // Not a limit a helper under blows runs into (it was 6 s, and they did):
    // only the end of an attempt that is getting nowhere.
    REQUIRE(defaults.maxSeconds == 20.0);
    REQUIRE(defaults.restSeconds == 5.0);
    REQUIRE(defaults.Clamped() == defaults);
}

TEST_CASE("the ini's balance becomes the tuning a raise runs on", "[helpup]")
{
    REQUIRE(StyleOf(fhu::Settings{}) == HelpUpStyle{});

    fhu::Settings settings;
    settings.holdSeconds = 4.5;
    settings.raiseHealthPercent = 50.0f;
    settings.staminaCostPercent = 0.0f;
    settings.coverPercent = 75.0f;
    settings.retreatHealthPercent = 10.0f;
    settings.restSeconds = 2.0;
    const HelpUpStyle style = StyleOf(settings);
    REQUIRE(style.holdSeconds == 4.5);
    REQUIRE(style.raiseHealth == Catch::Approx(0.5f));
    REQUIRE(style.staminaCost == 0.0f);
    REQUIRE(style.shield == Catch::Approx(0.75f));
    REQUIRE(style.bailHealth == Catch::Approx(0.1f));
    REQUIRE(style.restSeconds == 2.0);
    REQUIRE(style.reach == HelpUpStyle{}.reach);
    REQUIRE(style.maxSeconds == HelpUpStyle{}.maxSeconds);

    // Whatever is handed in, the tuning stays in its ranges.
    settings.raiseHealthPercent = 5000.0f;
    REQUIRE(StyleOf(settings).raiseHealth == HelpUpStyle::kRaiseMax);
}

TEST_CASE("between two steps the ring fills at the pace of the moment, and stands still while it is broken", "[helpup]")
{
    // Seen in play 2026-12-11: told its fill only twice a second, the ring
    // was at three quarters when the fallen stood.
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    REQUIRE(HelpUpFillRate(state, kStyle) == Catch::Approx(1.0 / kStyle.holdSeconds));

    HelpUpSeen knocked = ByThem();
    knocked.helperKnocked = true;
    REQUIRE(AdvanceHelpUp(state, knocked, 0.5, kStyle) == HelpUpEnd::None);
    REQUIRE(HelpUpFillRate(state, kStyle) == 0.0f);
    REQUIRE(AdvanceHelpUp(state, ByThem(), 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE(HelpUpFillRate(state, kStyle) > 0.0f);

    // Running over: nothing fills.
    const HelpUpState running = BeginHelpUp(0.0, kStyle, 800.0f, true);
    REQUIRE(HelpUpFillRate(running, kStyle) == 0.0f);
    // A moment of no length is full already.
    HelpUpStyle instant = kStyle;
    instant.holdSeconds = 0.0;
    REQUIRE(HelpUpFillRate(state, instant) == 0.0f);
}

TEST_CASE("the player knocked out of reach mid-help keeps what is held, and goes on once back", "[helpup]")
{
    // From play (2026-12-13 17:40:46): 2.5 s held by Lydia, a troll's blow,
    // three looks out of reach, back -- the moment began again from nothing.
    const HelpUpStyle style; // 3 s by them, 20 s in all
    HelpUpState player = BeginHelpUp(0.0, style);
    HelpUpSeen near = ByThem();
    near.helperLeavesWhenAway = true;
    HelpUpSeen away = ByThem(style.reach + 50.0f);
    away.helperLeavesWhenAway = true;
    for (double t = 0.5; t <= 2.5 + 1e-9; t += 0.5)
        REQUIRE(AdvanceHelpUp(player, near, t, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(player, away, 3.0, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(player, away, 3.5, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(player, away, 4.0, style) == HelpUpEnd::None);
    REQUIRE(player.held == Catch::Approx(2.5));
    REQUIRE(AdvanceHelpUp(player, near, 4.5, style) == HelpUpEnd::Raised);
}

TEST_CASE("the player who walks off lets go once away a while; a follower only pauses", "[helpup]")
{
    const HelpUpStyle style;
    HelpUpState player = BeginHelpUp(0.0, style);
    HelpUpSeen away = ByThem(style.reach + 50.0f);
    away.helperLeavesWhenAway = true;
    REQUIRE(AdvanceHelpUp(player, ByThem(), 0.5, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(player, away, 1.0, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(player, away, 0.5 + kWalkAwaySeconds - 0.5, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(player, away, 0.5 + kWalkAwaySeconds, style) == HelpUpEnd::WalkedAway);
    REQUIRE_FALSE(RestsAfter(HelpUpEnd::WalkedAway));

    // Away, back, away again: the count starts over each time.
    HelpUpSeen near = ByThem();
    near.helperLeavesWhenAway = true;
    HelpUpState comesBack = BeginHelpUp(0.0, style);
    REQUIRE(AdvanceHelpUp(comesBack, away, 2.5, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(comesBack, near, 3.0, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(comesBack, away, 5.0, style) == HelpUpEnd::None);

    HelpUpState follower = BeginHelpUp(0.0, kStyle);
    REQUIRE(AdvanceHelpUp(follower, ByThem(kStyle.reach + 50.0f), 1.0, kStyle) == HelpUpEnd::None);
}

TEST_CASE("the player knocked down out of reach for long is not taken to have walked off", "[helpup]")
{
    const HelpUpStyle style;
    HelpUpState player = BeginHelpUp(0.0, style);
    HelpUpSeen knocked = ByThem(style.reach + 50.0f);
    knocked.helperLeavesWhenAway = true;
    knocked.helperKnocked = true;
    REQUIRE(AdvanceHelpUp(player, ByThem(), 0.5, style) == HelpUpEnd::None);
    for (double t = 1.0; t <= 6.0 + 1e-9; t += 0.5)
        REQUIRE(AdvanceHelpUp(player, knocked, t, style) == HelpUpEnd::None);
    // On their feet and still out of reach: only now does walking off count.
    HelpUpSeen away = knocked;
    away.helperKnocked = false;
    REQUIRE(AdvanceHelpUp(player, away, 6.5, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(player, ByThem(), 7.0, style) == HelpUpEnd::None);
    REQUIRE(player.held == Catch::Approx(1.0));
}

TEST_CASE("a follower pulled out of reach and staying out is the helper no more, so another can come", "[helpup]")
{
    // From play (2026-12-13 19:42): Lydia held 2 s by the fallen player, the
    // fight pulled her away, and the attempt sat paused for 18 s with nobody
    // else allowed to come.
    const HelpUpStyle style;
    HelpUpState follower = BeginHelpUp(0.0, style);
    const HelpUpSeen away = ByThem(style.reach + 50.0f);
    REQUIRE(AdvanceHelpUp(follower, ByThem(), 2.0, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(follower, away, 2.5, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(follower, away, 2.0 + kStraySeconds - 0.5, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(follower, away, 2.0 + kStraySeconds, style) == HelpUpEnd::Strayed);
    // They fight on a moment before trying again: the next one goes first.
    REQUIRE(RestsAfter(HelpUpEnd::Strayed));
    REQUIRE(std::string(ToString(HelpUpEnd::Strayed)) != "?");
}

TEST_CASE("a follower back within reach in time goes on from where they were; a knock is not straying", "[helpup]")
{
    const HelpUpStyle style;
    HelpUpState back = BeginHelpUp(0.0, style);
    const HelpUpSeen away = ByThem(style.reach + 50.0f);
    REQUIRE(AdvanceHelpUp(back, ByThem(), 2.0, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(back, away, 2.0 + kStraySeconds - 0.5, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(back, ByThem(), 4.0, style) == HelpUpEnd::None);
    // What was held is kept, and the step back within reach adds to it.
    REQUIRE(back.held == Catch::Approx(2.5));
    // Out again: the time away is counted from nothing.
    REQUIRE(AdvanceHelpUp(back, away, 4.0 + kStraySeconds - 0.5, style) == HelpUpEnd::None);

    HelpUpState knocked = BeginHelpUp(0.0, style);
    HelpUpSeen down = away;
    down.helperKnocked = true;
    REQUIRE(AdvanceHelpUp(knocked, ByThem(), 1.0, style) == HelpUpEnd::None);
    for (double t = 1.5; t <= 8.0 + 1e-9; t += 0.5)
        REQUIRE(AdvanceHelpUp(knocked, down, t, style) == HelpUpEnd::None);
}

TEST_CASE("the time by the fallen is the fallen's: the next attempt goes on from what was held", "[helpup]")
{
    // The user, 2026-12-13: the ring belongs to the one down. A helper pulled
    // away, or another come in their place, does not begin it again.
    const HelpUpStyle style; // 3 s
    HelpUpState next = BeginHelpUp(10.0, style, 0.0f, false, kApproachMaxSeconds, /*held*/ 2.0);
    REQUIRE(next.held == 2.0);
    REQUIRE(HelpUpProgress(next, 10.0, style) == Catch::Approx(2.0f / 3.0f));
    REQUIRE(AdvanceHelpUp(next, ByThem(), 10.5, style) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(next, ByThem(), 11.0, style) == HelpUpEnd::Raised);

    // Running over, the ring shows what is held already and waits there.
    HelpUpState running = BeginHelpUp(10.0, style, 800.0f, true, kApproachMaxSeconds, 1.5);
    REQUIRE(running.walking);
    REQUIRE(AdvanceHelpUp(running, ByThem(600.0f), 11.0, style) == HelpUpEnd::None);
    REQUIRE(HelpUpProgress(running, 11.0, style) == Catch::Approx(0.5f));
    REQUIRE(HelpUpProgress(running, 12.0, style) == Catch::Approx(0.5f));
    REQUIRE(HelpUpFillRate(running, style) == 0.0f);
}

TEST_CASE("called to the fallen player: said, and no rest after it", "[helpup]")
{
    REQUIRE(std::string{ToString(HelpUpEnd::CalledAway)} == "called to the fallen player");
    REQUIRE_FALSE(RestsAfter(HelpUpEnd::CalledAway));
}

TEST_CASE("the area holds a helper close on the way, and gives room to fight once by the fallen", "[helpup]")
{
    // The user, 2026-12-18: Jenassa stood idle by the fallen player held
    // within 100; 100 on the way brings them well inside the ring, 180 by
    // the fallen leaves room to fight and keeps them in the ring of 200.
    REQUIRE(HoldRadius(/*walking*/ true, 200.0f) == 100.0f);
    REQUIRE(HoldRadius(false, 200.0f) == 180.0f);
    // A wider reach does not widen the room past 180; a narrow one keeps
    // 20 inside it, and never less than the way's 100.
    REQUIRE(HoldRadius(false, 600.0f) == 180.0f);
    REQUIRE(HoldRadius(false, 150.0f) == 130.0f);
    REQUIRE(HoldRadius(false, 100.0f) == 100.0f);
}

// The paired animation (0.4.0): the ring full, the fallen stays down until the
// pair plays, and no longer than ten seconds (the user, 2026-12-19).
namespace
{
HelpUpSeen WaitingFor(float distance = 120.0f)
{
    HelpUpSeen seen = ByThem(distance);
    seen.fullWaits = true;
    return seen;
}
} // namespace

TEST_CASE("the ring full, an animation to come is waited for; ten seconds without it, the plain raise", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    REQUIRE(AdvanceHelpUp(state, WaitingFor(), 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE_FALSE(RingFull(state));
    REQUIRE(AdvanceHelpUp(state, WaitingFor(), 1.5, kStyle) == HelpUpEnd::None);
    REQUIRE(RingFull(state));
    REQUIRE(HelpUpProgress(state, 1.5, kStyle) == 1.0f);
    // Past the 4 s an attempt may take in all: the wait has a clock of its own.
    for (double at = 2.0; at < 1.5 + kFullWaitSeconds; at += 0.5)
        REQUIRE(AdvanceHelpUp(state, WaitingFor(), at, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(state, WaitingFor(), 1.5 + kFullWaitSeconds, kStyle) == HelpUpEnd::Raised);
}

TEST_CASE("the ring full and no animation to come: raised at once, as ever", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    REQUIRE(AdvanceHelpUp(state, WaitingFor(), 2.0, kStyle) == HelpUpEnd::None);
    // Nothing will play after all (first person, say).
    REQUIRE(AdvanceHelpUp(state, ByThem(), 2.5, kStyle) == HelpUpEnd::Raised);
}

// The user, 2026-12-19: a full ring is never lost. Whatever becomes of the
// helper while it waits, the fallen is raised, plainly.
TEST_CASE("a full ring that waits is not lost with its helper: raised all the same", "[helpup]")
{
    const auto full = [] {
        HelpUpState state = BeginHelpUp(0.0, kStyle);
        REQUIRE(AdvanceHelpUp(state, WaitingFor(), 2.0, kStyle) == HelpUpEnd::None);
        REQUIRE(RingFull(state));
        return state;
    };

    HelpUpState walked = full();
    HelpUpSeen away = WaitingFor(kStyle.reach + 50.0f);
    away.helperLeavesWhenAway = true;
    REQUIRE(AdvanceHelpUp(walked, away, 4.0, kStyle) == HelpUpEnd::None);
    REQUIRE(AdvanceHelpUp(walked, away, 2.0 + kWalkAwaySeconds, kStyle) == HelpUpEnd::WalkedAway);
    REQUIRE(FullRingRaises(walked, away, HelpUpEnd::WalkedAway));

    HelpUpState strayed = full();
    HelpUpSeen pulled = WaitingFor(kStyle.reach + 50.0f);
    REQUIRE(AdvanceHelpUp(strayed, pulled, 2.0 + kStraySeconds, kStyle) == HelpUpEnd::Strayed);
    REQUIRE(FullRingRaises(strayed, pulled, HelpUpEnd::Strayed));

    HelpUpState hurt = full();
    HelpUpSeen low = WaitingFor();
    low.helperHealthShare = 0.1f;
    REQUIRE(AdvanceHelpUp(hurt, low, 2.5, kStyle) == HelpUpEnd::HelperHurt);
    REQUIRE(FullRingRaises(hurt, low, HelpUpEnd::HelperHurt));

    HelpUpState fell = full();
    HelpUpSeen down = WaitingFor();
    down.helperAble = false;
    REQUIRE(AdvanceHelpUp(fell, down, 2.5, kStyle) == HelpUpEnd::HelperDown);
    REQUIRE(FullRingRaises(fell, down, HelpUpEnd::HelperDown));

    // Walked off after the animation could no more play (on a horse, say).
    HelpUpSeen rode = away;
    rode.fullWaits = false;
    REQUIRE(FullRingRaises(walked, rode, HelpUpEnd::WalkedAway));
}

TEST_CASE("a full ring raises nobody who is gone or up, and not as a fight ends", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    REQUIRE(AdvanceHelpUp(state, WaitingFor(), 2.0, kStyle) == HelpUpEnd::None);

    HelpUpState up = state;
    HelpUpSeen stood = WaitingFor();
    stood.targetDown = false;
    REQUIRE(AdvanceHelpUp(up, stood, 2.5, kStyle) == HelpUpEnd::AlreadyUp);
    REQUIRE_FALSE(FullRingRaises(up, stood, HelpUpEnd::AlreadyUp));
    REQUIRE_FALSE(FullRingRaises(state, WaitingFor(), HelpUpEnd::TargetGone));
    REQUIRE_FALSE(FullRingRaises(state, WaitingFor(), HelpUpEnd::CombatOver));
    REQUIRE_FALSE(FullRingRaises(state, WaitingFor(), HelpUpEnd::None));

    // Both at once: the helper down, and the fallen up or dead.
    stood.helperAble = false;
    REQUIRE_FALSE(FullRingRaises(up, stood, HelpUpEnd::HelperDown));
    HelpUpSeen gone = WaitingFor();
    gone.helperAble = false;
    gone.targetPresent = false;
    REQUIRE_FALSE(FullRingRaises(state, gone, HelpUpEnd::HelperDown));
}

TEST_CASE("a ring not full, or one that waited for nothing, raises nobody by itself", "[helpup]")
{
    HelpUpState part = BeginHelpUp(0.0, kStyle);
    REQUIRE(AdvanceHelpUp(part, WaitingFor(), 1.0, kStyle) == HelpUpEnd::None);
    REQUIRE_FALSE(FullRingRaises(part, WaitingFor(), HelpUpEnd::WalkedAway));

    // Still running over to a fallen whose time is all there: not by them.
    HelpUpState running = BeginHelpUp(0.0, kStyle, 900.0f, true, kApproachMaxSeconds, kStyle.holdSeconds);
    HelpUpSeen far = WaitingFor(900.0f);
    far.helperAble = false;
    REQUIRE(AdvanceHelpUp(running, far, 0.5, kStyle) == HelpUpEnd::HelperDown);
    REQUIRE_FALSE(FullRingRaises(running, far, HelpUpEnd::HelperDown));

    // No animation: the rule as it was without one.
    HelpUpState plain = BeginHelpUp(0.0, kStyle, 120.0f, false, kApproachMaxSeconds, kStyle.holdSeconds);
    HelpUpSeen knocked = ByThem();
    knocked.helperKnocked = true;
    REQUIRE(AdvanceHelpUp(plain, knocked, 0.5, kStyle) == HelpUpEnd::None);
    REQUIRE_FALSE(FullRingRaises(plain, knocked, HelpUpEnd::HelperHurt));
}

TEST_CASE("another helper's animation is under way: the full ring is theirs", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    REQUIRE(AdvanceHelpUp(state, WaitingFor(), 2.0, kStyle) == HelpUpEnd::None);
    HelpUpSeen seen = WaitingFor(kStyle.reach + 50.0f);
    seen.pairedByAnother = true;
    REQUIRE_FALSE(FullRingRaises(state, seen, HelpUpEnd::Strayed));
}

TEST_CASE("a helper knocked about as the ten seconds end raises them once back, and from there in the end", "[helpup]")
{
    HelpUpState state = BeginHelpUp(0.0, kStyle);
    REQUIRE(AdvanceHelpUp(state, WaitingFor(), 1.5, kStyle) == HelpUpEnd::None);
    HelpUpSeen knocked = WaitingFor();
    knocked.helperKnocked = true;
    const double over = 1.5 + kFullWaitSeconds;
    REQUIRE(AdvanceHelpUp(state, knocked, over, kStyle) == HelpUpEnd::None);
    HelpUpState never = state;
    REQUIRE(AdvanceHelpUp(state, WaitingFor(), over + 0.5, kStyle) == HelpUpEnd::Raised);
    REQUIRE(AdvanceHelpUp(never, knocked, over + kFullGraceSeconds, kStyle) == HelpUpEnd::Timeout);
    REQUIRE(FullRingRaises(never, knocked, HelpUpEnd::Timeout));
}

TEST_CASE("whoever comes next to a full ring has their own ten seconds; time spent empties it", "[helpup]")
{
    HelpUpState next = BeginHelpUp(20.0, kStyle, 120.0f, false, kApproachMaxSeconds, kStyle.holdSeconds);
    REQUIRE_FALSE(RingFull(next));
    REQUIRE(AdvanceHelpUp(next, WaitingFor(), 20.5, kStyle) == HelpUpEnd::None);
    REQUIRE(RingFull(next));
    REQUIRE(AdvanceHelpUp(next, WaitingFor(), 20.5 + kFullWaitSeconds - 0.5, kStyle) == HelpUpEnd::None);
    REQUIRE(FullRingRaises(next, WaitingFor(), HelpUpEnd::Strayed));
    next.held = 0.0; // a raise that did not take
    REQUIRE(AdvanceHelpUp(next, WaitingFor(), 30.5, kStyle) == HelpUpEnd::None);
    REQUIRE_FALSE(RingFull(next));
    REQUIRE_FALSE(FullRingRaises(next, WaitingFor(), HelpUpEnd::Strayed));
}

TEST_CASE("one of the party has had all the help of a fight at the limit, and never without one", "[helpup]")
{
    REQUIRE_FALSE(HelpedEnough(0, 3));
    REQUIRE_FALSE(HelpedEnough(2, 3));
    REQUIRE(HelpedEnough(3, 3));
    REQUIRE(HelpedEnough(4, 3)); // the limit lowered in the middle of a fight
    REQUIRE(HelpedEnough(1, 1));
    REQUIRE_FALSE(HelpedEnough(50, 0));
}

TEST_CASE("made way for the player: said, and no rest after it", "[helpup]")
{
    REQUIRE(std::string{ToString(HelpUpEnd::MadeWay)} == "made way for the player");
    REQUIRE_FALSE(RestsAfter(HelpUpEnd::MadeWay));
}
