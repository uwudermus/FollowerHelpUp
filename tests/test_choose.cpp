// Who runs to whom: the fallen of the party matched with the followers able
// to help (core/Choose.h). No Skyrim.

#include "core/Choose.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <string>
#include <vector>

using namespace fhu;

namespace
{

constexpr ActorId kLydia = 0xA2C94, kJenassa = 0xE1BA9, kFaendal = 0x1348C, kUthgerd = 0x918E2;
constexpr float kHold = 200.0f;

// A follower in the fight, on their feet, with the stamina for it, who runs
// as far as the default and stands `distances` from each of the fallen.
HelperSeen Helper(ActorId id, std::vector<float> distances, float runDistance = 1536.0f)
{
    HelperSeen h;
    h.id = id;
    h.stamina = 100.0f;
    h.staminaCost = 30.0f;
    h.runDistance = runDistance;
    h.distanceTo = std::move(distances);
    return h;
}

FallenSeen Down(ActorId id)
{
    FallenSeen f;
    f.id = id;
    return f;
}

} // namespace

TEST_CASE("the nearest follower able to help goes", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa)};
    const std::vector<HelperSeen> helpers{Helper(kLydia, {900.0f}), Helper(kFaendal, {400.0f})};

    const auto pairs = ChooseHelpers(fallen, helpers, kHold);
    REQUIRE(pairs.size() == 1);
    REQUIRE(pairs[0].helper == kFaendal);
    REQUIRE(pairs[0].fallen == kJenassa);
    REQUIRE(pairs[0].distance == 400.0f);
}

TEST_CASE("a follower runs no further than their own distance", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa)};

    REQUIRE(ChooseHelpers(fallen, std::vector{Helper(kLydia, {700.0f}, 600.0f)}, kHold).empty());
    REQUIRE(ChooseHelpers(fallen, std::vector{Helper(kLydia, {700.0f}, 800.0f)}, kHold).size() == 1);
    // On the line itself: still theirs.
    REQUIRE(ChooseHelpers(fallen, std::vector{Helper(kLydia, {600.0f}, 600.0f)}, kHold).size() == 1);
}

TEST_CASE("a run distance of zero means this follower never helps, however near", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa)};
    REQUIRE(ChooseHelpers(fallen, std::vector{Helper(kLydia, {50.0f}, 0.0f)}, kHold).empty());
    REQUIRE(ChooseHelpers(fallen, std::vector{Helper(kLydia, {0.0f}, 0.0f)}, kHold).empty());
}

TEST_CASE("where a follower cannot be drawn through the fight, only one already by the fallen helps", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa)};
    HelperSeen near = Helper(kLydia, {150.0f});
    near.canRun = false;
    HelperSeen far = Helper(kLydia, {300.0f});
    far.canRun = false;

    REQUIRE(ChooseHelpers(fallen, std::vector{near}, kHold).size() == 1);
    REQUIRE(ChooseHelpers(fallen, std::vector{far}, kHold).empty());
}

TEST_CASE("a follower who cannot help does not: too tired, busy, resting, down, out of the fight", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa)};

    HelperSeen tired = Helper(kLydia, {300.0f});
    tired.stamina = 29.0f;
    REQUIRE(ChooseHelpers(fallen, std::vector{tired}, kHold).empty());
    tired.stamina = 30.0f; // just enough
    REQUIRE(ChooseHelpers(fallen, std::vector{tired}, kHold).size() == 1);

    HelperSeen busy = Helper(kLydia, {300.0f});
    busy.busy = true;
    REQUIRE(ChooseHelpers(fallen, std::vector{busy}, kHold).empty());

    HelperSeen resting = Helper(kLydia, {300.0f});
    resting.resting = true;
    REQUIRE(ChooseHelpers(fallen, std::vector{resting}, kHold).empty());

    HelperSeen down = Helper(kLydia, {300.0f});
    down.able = false;
    REQUIRE(ChooseHelpers(fallen, std::vector{down}, kHold).empty());

    HelperSeen idle = Helper(kLydia, {300.0f});
    idle.inCombat = false;
    REQUIRE(ChooseHelpers(fallen, std::vector{idle}, kHold).empty());
}

TEST_CASE("someone raised once this fight, or with a helper already at them, gets nobody", "[choose]")
{
    const std::vector<HelperSeen> helpers{Helper(kLydia, {300.0f})};

    FallenSeen raised = Down(kJenassa);
    raised.raisedThisFight = true;
    REQUIRE(ChooseHelpers(std::vector{raised}, helpers, kHold).empty());

    FallenSeen helped = Down(kJenassa);
    helped.beingHelped = true;
    REQUIRE(ChooseHelpers(std::vector{helped}, helpers, kHold).empty());
}

TEST_CASE("one helper and two fallen: the nearer is helped, and nobody is promised twice", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa), Down(kFaendal)};
    const std::vector<HelperSeen> helpers{Helper(kLydia, {800.0f, 300.0f})};

    const auto pairs = ChooseHelpers(fallen, helpers, kHold);
    REQUIRE(pairs.size() == 1);
    REQUIRE(pairs[0].helper == kLydia);
    REQUIRE(pairs[0].fallen == kFaendal);
}

TEST_CASE("two helpers and one fallen: one goes, the other fights on", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa)};
    const std::vector<HelperSeen> helpers{Helper(kLydia, {500.0f}), Helper(kFaendal, {300.0f})};

    const auto pairs = ChooseHelpers(fallen, helpers, kHold);
    REQUIRE(pairs.size() == 1);
    REQUIRE(pairs[0].helper == kFaendal);
}

TEST_CASE("two helpers and two fallen are paired from the nearest pair on", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa), Down(kUthgerd)};
    // Lydia is nearest to Jenassa; Faendal is nearer to Jenassa too, but she
    // is taken, so he goes to Uthgerd.
    const std::vector<HelperSeen> helpers{Helper(kLydia, {100.0f, 900.0f}), Helper(kFaendal, {200.0f, 300.0f})};

    const auto pairs = ChooseHelpers(fallen, helpers, kHold);
    REQUIRE(pairs.size() == 2);
    REQUIRE(pairs[0].helper == kLydia);
    REQUIRE(pairs[0].fallen == kJenassa);
    REQUIRE(pairs[1].helper == kFaendal);
    REQUIRE(pairs[1].fallen == kUthgerd);
}

TEST_CASE("an equal distance is settled the same way every time", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa)};
    const std::vector<HelperSeen> oneWay{Helper(kLydia, {300.0f}), Helper(kFaendal, {300.0f})};
    const std::vector<HelperSeen> other{Helper(kFaendal, {300.0f}), Helper(kLydia, {300.0f})};

    const auto a = ChooseHelpers(fallen, oneWay, kHold);
    const auto b = ChooseHelpers(fallen, other, kHold);
    REQUIRE(a.size() == 1);
    REQUIRE(b.size() == 1);
    REQUIRE(a[0].helper == b[0].helper);
}

TEST_CASE("nobody helps themself up, and a list of distances cut short is no pairing and no crash", "[choose]")
{
    // The same id on both sides cannot happen in play (the fallen are not
    // able); should it, it is no pair.
    REQUIRE(ChooseHelpers(std::vector{Down(kLydia)}, std::vector{Helper(kLydia, {0.0f})}, kHold).empty());

    const std::vector<FallenSeen> fallen{Down(kJenassa), Down(kUthgerd)};
    const auto pairs = ChooseHelpers(fallen, std::vector{Helper(kLydia, {900.0f})}, kHold);
    REQUIRE(pairs.size() == 1);
    REQUIRE(pairs[0].fallen == kJenassa);

    REQUIRE(ChooseHelpers(fallen, std::vector{Helper(kLydia, {})}, kHold).empty());
    REQUIRE(ChooseHelpers({}, std::vector{Helper(kLydia, {})}, kHold).empty());
    REQUIRE(ChooseHelpers(fallen, {}, kHold).empty());
}

TEST_CASE("a distance that is not a number pairs nobody, and does not upset the others", "[choose]")
{
    // An actor thrown out of the world by the physics has no position.
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const std::vector<FallenSeen> fallen{Down(kJenassa)};

    REQUIRE(ChooseHelpers(fallen, std::vector{Helper(kLydia, {nan})}, kHold).empty());
    REQUIRE(ChooseHelpers(fallen, std::vector{Helper(kLydia, {inf})}, kHold).empty());
    REQUIRE(ChooseHelpers(fallen, std::vector{Helper(kLydia, {-nan})}, kHold).empty());

    const auto pairs =
        ChooseHelpers(fallen, std::vector{Helper(kLydia, {nan}), Helper(kFaendal, {700.0f}), Helper(kUthgerd, {nan})},
                      kHold);
    REQUIRE(pairs.size() == 1);
    REQUIRE(pairs[0].helper == kFaendal);

    HelperSeen lost = Helper(kLydia, {300.0f});
    lost.runDistance = nan;
    REQUIRE(ChooseHelpers(fallen, std::vector{lost}, kHold).empty());
}

TEST_CASE("why a follower does not help is one reason, the first that holds", "[choose]")
{
    const ActorId fallen = kJenassa;

    REQUIRE(WhyNoHelp(Helper(kLydia, {300.0f}), 0, fallen, kHold) == NoHelp::None);

    HelperSeen down = Helper(kLydia, {300.0f});
    down.able = false;
    REQUIRE(WhyNoHelp(down, 0, fallen, kHold) == NoHelp::Down);

    HelperSeen idle = Helper(kLydia, {300.0f});
    idle.inCombat = false;
    REQUIRE(WhyNoHelp(idle, 0, fallen, kHold) == NoHelp::NotInFight);

    HelperSeen busy = Helper(kLydia, {300.0f});
    busy.busy = true;
    REQUIRE(WhyNoHelp(busy, 0, fallen, kHold) == NoHelp::Busy);

    HelperSeen resting = Helper(kLydia, {300.0f});
    resting.resting = true;
    REQUIRE(WhyNoHelp(resting, 0, fallen, kHold) == NoHelp::Resting);

    REQUIRE(WhyNoHelp(Helper(kLydia, {300.0f}, 0.0f), 0, fallen, kHold) == NoHelp::SwitchedOff);

    HelperSeen tired = Helper(kLydia, {300.0f});
    tired.stamina = 29.0f;
    REQUIRE(WhyNoHelp(tired, 0, fallen, kHold) == NoHelp::Tired);

    REQUIRE(WhyNoHelp(Helper(kLydia, {1600.0f}), 0, fallen, kHold) == NoHelp::TooFar);

    HelperSeen undrawn = Helper(kLydia, {300.0f});
    undrawn.canRun = false;
    REQUIRE(WhyNoHelp(undrawn, 0, fallen, kHold) == NoHelp::CannotBeDrawn);

    // No distance known to this one of the fallen, or one that is no number.
    REQUIRE(WhyNoHelp(Helper(kLydia, {300.0f}), 1, fallen, kHold) == NoHelp::NoDistance);
    REQUIRE(WhyNoHelp(Helper(kLydia, {std::numeric_limits<float>::quiet_NaN()}), 0, fallen, kHold) ==
            NoHelp::NoDistance);

    REQUIRE(WhyNoHelp(Helper(kJenassa, {0.0f}), 0, fallen, kHold) == NoHelp::Self);

    // Out of the fight AND too tired: the first is said.
    HelperSeen both = Helper(kLydia, {300.0f});
    both.inCombat = false;
    both.stamina = 0.0f;
    REQUIRE(WhyNoHelp(both, 0, fallen, kHold) == NoHelp::NotInFight);
}

TEST_CASE("every reason not to help has its words, and a pair is chosen exactly when there is none", "[choose]")
{
    for (const auto why : {NoHelp::None, NoHelp::Self, NoHelp::Down, NoHelp::GettingUp, NoHelp::NotInFight, NoHelp::Busy, NoHelp::Resting,
                           NoHelp::SwitchedOff, NoHelp::Tired, NoHelp::NoDistance, NoHelp::TooFar,
                           NoHelp::CannotBeDrawn})
        REQUIRE(std::string(ToString(why)) != "?");

    const std::vector<FallenSeen> fallen{Down(kJenassa)};
    HelperSeen tired = Helper(kLydia, {300.0f});
    tired.stamina = 0.0f;
    REQUIRE(WhyNoHelp(tired, 0, kJenassa, kHold) != NoHelp::None);
    REQUIRE(ChooseHelpers(fallen, std::vector{tired}, kHold).empty());
    tired.stamina = 100.0f;
    REQUIRE(WhyNoHelp(tired, 0, kJenassa, kHold) == NoHelp::None);
    REQUIRE(ChooseHelpers(fallen, std::vector{tired}, kHold).size() == 1);
}

TEST_CASE("one still being pulled up helps nobody, the player neither, till the animation is over", "[choose]")
{
    HelperSeen raised = Helper(kJenassa, {100.0f});
    raised.inRaise = true;
    REQUIRE(WhyNoHelp(raised, 0, kUthgerd, kHold) == NoHelp::GettingUp);
    REQUIRE(WhyNoHelp(raised, 0, 0x14, kHold, true) == NoHelp::GettingUp);

    // Another goes meanwhile, however much farther.
    const std::vector<FallenSeen> fallen{Down(kUthgerd)};
    const auto pairs = ChooseHelpers(fallen, std::vector<HelperSeen>{raised, Helper(kLydia, {900.0f})}, kHold);
    REQUIRE(pairs.size() == 1);
    REQUIRE(pairs[0].helper == kLydia);

    raised.inRaise = false;
    REQUIRE(WhyNoHelp(raised, 0, kUthgerd, kHold) == NoHelp::None);
}

TEST_CASE("a follower too hurt themself does not go to help", "[choose]")
{
    const std::vector<FallenSeen> fallen{Down(kJenassa)};
    HelperSeen hurt = Helper(kLydia, {300.0f});
    hurt.minHealthShare = 0.25f;
    hurt.healthShare = 0.2f;
    REQUIRE(WhyNoHelp(hurt, 0, kJenassa, kHold) == NoHelp::Hurt);
    REQUIRE(ChooseHelpers(fallen, std::vector{hurt}, kHold).empty());
    REQUIRE(std::string(ToString(NoHelp::Hurt)) != "?");

    hurt.healthShare = 0.25f;
    REQUIRE(WhyNoHelp(hurt, 0, kJenassa, kHold) == NoHelp::None);
    REQUIRE(ChooseHelpers(fallen, std::vector{hurt}, kHold).size() == 1);

    // By default nobody is held back by their health.
    REQUIRE(WhyNoHelp(Helper(kLydia, {300.0f}), 0, kJenassa, kHold) == NoHelp::None);
}

TEST_CASE("the player down goes before a follower down, however much nearer the follower", "[choose]")
{
    constexpr ActorId kPlayer = 0x14;
    FallenSeen player = Down(kPlayer);
    player.first = true;
    const std::vector<FallenSeen> fallen{Down(kJenassa), player};
    const std::vector<HelperSeen> helpers{Helper(kLydia, {100.0f, 900.0f}), Helper(kFaendal, {150.0f, 1000.0f})};

    const auto pairs = ChooseHelpers(fallen, helpers, kHold);
    REQUIRE(pairs.size() == 2);
    // The nearer of the two helpers goes to the player; the other to Jenassa.
    REQUIRE(pairs[0] == Pairing{kLydia, kPlayer, 900.0f});
    REQUIRE(pairs[1] == Pairing{kFaendal, kJenassa, 150.0f});
}

TEST_CASE("nobody goes to one who fell a moment ago: the fall plays out first", "[choose]")
{
    FallenSeen justFell = Down(kJenassa);
    justFell.downFor = kHelpDelaySeconds - 0.5;
    const std::vector<HelperSeen> helpers{Helper(kLydia, {50.0f})};
    REQUIRE(ChooseHelpers(std::vector{justFell}, helpers, kHold).empty());

    // A second later: the one standing by them goes.
    justFell.downFor = kHelpDelaySeconds;
    REQUIRE(ChooseHelpers(std::vector{justFell}, helpers, kHold).size() == 1);

    // One who fell a moment ago does not hold up help for another down longer.
    FallenSeen longer = Down(kFaendal);
    FallenSeen fresh = Down(kJenassa);
    fresh.downFor = 0.0;
    fresh.first = true;
    const auto pairs = ChooseHelpers(std::vector{fresh, longer}, std::vector{Helper(kLydia, {50.0f, 300.0f})}, kHold);
    REQUIRE(pairs.size() == 1);
    REQUIRE(pairs[0].fallen == kFaendal);
}

TEST_CASE("to the player down a follower goes tired or resting; to a follower down, neither", "[choose]")
{
    // The user, 2026-12-13: followers standing by a fallen player and not
    // coming reads as broken. Their fall is the game over; stamina and the
    // rest after an attempt hold nobody back from it.
    constexpr ActorId kPlayer = 0x14;
    FallenSeen player = Down(kPlayer);
    player.first = true;

    HelperSeen tired = Helper(kLydia, {300.0f});
    tired.stamina = 5.0f;
    REQUIRE(WhyNoHelp(tired, 0, kPlayer, kHold, true) == NoHelp::None);
    REQUIRE(WhyNoHelp(tired, 0, kJenassa, kHold) == NoHelp::Tired);
    REQUIRE(ChooseHelpers(std::vector{player}, std::vector{tired}, kHold) ==
            std::vector<Pairing>{{kLydia, kPlayer, 300.0f}});
    REQUIRE(ChooseHelpers(std::vector{Down(kJenassa)}, std::vector{tired}, kHold).empty());

    HelperSeen resting = Helper(kLydia, {300.0f});
    resting.resting = true;
    REQUIRE(WhyNoHelp(resting, 0, kPlayer, kHold, true) == NoHelp::None);
    REQUIRE(WhyNoHelp(resting, 0, kJenassa, kHold) == NoHelp::Resting);
    REQUIRE(ChooseHelpers(std::vector{player}, std::vector{resting}, kHold).size() == 1);

    // Everything else still holds them back, from the player too.
    HelperSeen hurt = Helper(kLydia, {300.0f});
    hurt.healthShare = 0.03f;
    hurt.minHealthShare = 0.25f;
    REQUIRE(WhyNoHelp(hurt, 0, kPlayer, kHold, true) == NoHelp::Hurt);
    HelperSeen far = Helper(kLydia, {3000.0f});
    REQUIRE(WhyNoHelp(far, 0, kPlayer, kHold, true) == NoHelp::TooFar);
}

TEST_CASE("the one who failed last for a fallen lets another go first, resting or not", "[choose]")
{
    // From play (2026-12-13 19:42): Lydia set out to the fallen player again
    // and again while Jenassa stood free. Told apart from the rest after a
    // failure: with a rest of no length the same one was asked every tick.
    constexpr ActorId kPlayer = 0x14;
    FallenSeen player = Down(kPlayer);
    player.first = true;
    player.lastFailed = kLydia;
    const HelperSeen lydia = Helper(kLydia, {300.0f});
    const HelperSeen jenassa = Helper(kJenassa, {900.0f});
    REQUIRE(ChooseHelpers(std::vector{player}, std::vector{lydia, jenassa}, kHold) ==
            std::vector<Pairing>{{kJenassa, kPlayer, 900.0f}});

    // Nobody else able: the one who failed goes again.
    const HelperSeen far = Helper(kJenassa, {5000.0f});
    REQUIRE(ChooseHelpers(std::vector{player}, std::vector{lydia, far}, kHold) ==
            std::vector<Pairing>{{kLydia, kPlayer, 300.0f}});

    // Nobody having failed, the nearer goes, as ever.
    player.lastFailed = 0;
    REQUIRE(ChooseHelpers(std::vector{player}, std::vector{lydia, jenassa}, kHold) ==
            std::vector<Pairing>{{kLydia, kPlayer, 300.0f}});

    // The same between followers.
    FallenSeen faendal = Down(kFaendal);
    faendal.lastFailed = kLydia;
    REQUIRE(ChooseHelpers(std::vector{faendal}, std::vector{lydia, jenassa}, kHold) ==
            std::vector<Pairing>{{kJenassa, kFaendal, 900.0f}});

    // Resting alone puts nobody behind another on the way to the player.
    HelperSeen rested = lydia;
    rested.resting = true;
    player.lastFailed = 0;
    REQUIRE(ChooseHelpers(std::vector{player}, std::vector{rested, jenassa}, kHold) ==
            std::vector<Pairing>{{kLydia, kPlayer, 300.0f}});
}

TEST_CASE("fewer failures for a fallen go first: three who could not get there let a fourth go", "[choose]")
{
    // The review of rc1 (2026-12-16): only the last one who failed was told
    // apart, so three who could not get through took turns and the fourth,
    // farthest, was never sent.
    constexpr ActorId kPlayer = 0x14;
    FallenSeen player = Down(kPlayer);
    player.first = true;
    player.failures = {kLydia, kJenassa, kFaendal};
    player.lastFailed = kFaendal;
    const std::vector<HelperSeen> four{Helper(kLydia, {300.0f}), Helper(kJenassa, {350.0f}),
                                       Helper(kFaendal, {400.0f}), Helper(kUthgerd, {1200.0f})};
    REQUIRE(ChooseHelpers(std::vector{player}, four, kHold) == std::vector<Pairing>{{kUthgerd, kPlayer, 1200.0f}});

    // Each failed once more than Uthgerd still: the one with fewer goes,
    // whoever is nearer.
    player.failures = {kLydia, kLydia, kJenassa, kFaendal, kUthgerd};
    player.lastFailed = kUthgerd;
    REQUIRE(ChooseHelpers(std::vector{player}, four, kHold) == std::vector<Pairing>{{kJenassa, kPlayer, 350.0f}});

    // As many failures each: the one who failed last still waits.
    player.failures = {kLydia, kJenassa};
    player.lastFailed = kLydia;
    const std::vector<HelperSeen> two{Helper(kLydia, {300.0f}), Helper(kJenassa, {900.0f})};
    REQUIRE(ChooseHelpers(std::vector{player}, two, kHold) == std::vector<Pairing>{{kJenassa, kPlayer, 900.0f}});
}

TEST_CASE("one who fought in this fall goes to the fallen player though out of combat a moment", "[choose]")
{
    // Under the run order and just after it, a helper is out of combat by
    // our doing; pushed from the player then, they were not sent back.
    HelperSeen lydia = Helper(kLydia, {400.0f});
    lydia.inCombat = false;
    lydia.foughtThisFall = true;
    FallenSeen player = Down(0x14);
    player.first = true;
    REQUIRE(WhyNoHelp(lydia, 0, player.id, kHold, true) == NoHelp::None);
    REQUIRE(ChooseHelpers(std::vector{player}, std::vector{lydia}, kHold).size() == 1);

    // Not to a fallen follower: there the fight is read as before.
    REQUIRE(WhyNoHelp(lydia, 0, kJenassa, kHold, false) == NoHelp::NotInFight);
    // And not one who never fought in it: a follower told to wait stays out.
    lydia.foughtThisFall = false;
    REQUIRE(WhyNoHelp(lydia, 0, player.id, kHold, true) == NoHelp::NotInFight);
}

TEST_CASE("one just stood up is helped by nobody for a while, once a fight or not", "[choose]")
{
    // A defeat mod keeps the player "down" a moment after the raise; with
    // once a fight off a second helper began and the raise was paid twice
    // (review of rc1).
    FallenSeen player = Down(0x14);
    player.first = true;
    player.justRaised = true;
    REQUIRE(ChooseHelpers(std::vector{player}, std::vector{Helper(kLydia, {300.0f})}, kHold).empty());
    player.justRaised = false;
    REQUIRE(ChooseHelpers(std::vector{player}, std::vector{Helper(kLydia, {300.0f})}, kHold).size() == 1);
}

TEST_CASE("the player down with nobody coming calls off the nearest follower helping another", "[choose]")
{
    constexpr ActorId kPlayer = 0x14;
    FallenSeen player = Down(kPlayer);
    player.first = true;
    const std::vector<BusyHelperSeen> busy{{kLydia, 900.0f, 2.5, NoHelp::None},
                                           {kJenassa, 400.0f, 1e9, NoHelp::None},
                                           {kFaendal, 200.0f, 3.0, NoHelp::TooFar}};
    // Jenassa, on her way to another: the nearest who could go to the player.
    REQUIRE(CallOffForPlayer(player, false, busy) == kJenassa);

    // One with a second or less left by the other finishes first.
    const std::vector<BusyHelperSeen> almost{{kLydia, 300.0f, 1.0, NoHelp::None},
                                             {kJenassa, 900.0f, 1.5, NoHelp::None}};
    REQUIRE(CallOffForPlayer(player, false, almost) == kJenassa);
    const std::vector<BusyHelperSeen> onlyAlmost{{kLydia, 300.0f, 0.5, NoHelp::None}};
    REQUIRE(CallOffForPlayer(player, false, onlyAlmost) == 0);

    // Somebody already on the way to the player: nobody is called off.
    REQUIRE(CallOffForPlayer(player, true, busy) == 0);
    // Not a moment after the fall, nor one raised this fight or just raised.
    FallenSeen fresh = player;
    fresh.downFor = 0.5;
    REQUIRE(CallOffForPlayer(fresh, false, busy) == 0);
    FallenSeen once = player;
    once.raisedThisFight = true;
    REQUIRE(CallOffForPlayer(once, false, busy) == 0);
    FallenSeen just = player;
    just.justRaised = true;
    REQUIRE(CallOffForPlayer(just, false, busy) == 0);
    // Only for the player: a downed follower calls nobody off.
    FallenSeen follower = Down(kUthgerd);
    REQUIRE(CallOffForPlayer(follower, false, busy) == 0);
    // Nobody busy, nobody called.
    REQUIRE(CallOffForPlayer(player, false, std::vector<BusyHelperSeen>{}) == 0);
}

TEST_CASE("the player standing by one a follower still runs to goes before them", "[choose]")
{
    // Seen 2026-12-22: Marcurio ran 13 s to Uthgerd and never got there, and
    // the player beside her was offered nothing all that time.
    const RunToSeen marcurio{kUthgerd, NoHelp::None, 1.0, 110.0f};
    REQUIRE(PlayerTakesOver(std::vector{marcurio}) == kUthgerd);

    // Not in passing: only once they have stood there a moment.
    RunToSeen passing = marcurio;
    passing.besideFor = 0.5;
    REQUIRE(PlayerTakesOver(std::vector{passing}) == 0);
    // Half seconds that do not add up to quite one.
    passing.besideFor = 1.0 - 1e-12;
    REQUIRE(PlayerTakesOver(std::vector{passing}) == kUthgerd);

    // One who could not help themself takes nobody's place.
    for (const NoHelp why : {NoHelp::Hurt, NoHelp::Tired, NoHelp::Busy, NoHelp::Resting, NoHelp::GettingUp,
                             NoHelp::TooFar, NoHelp::Down})
    {
        RunToSeen unable = marcurio;
        unable.ifPlayer = why;
        REQUIRE(PlayerTakesOver(std::vector{unable}) == 0);
    }

    // Two such: the nearer; at the same distance the lower id.
    const RunToSeen nearer{kJenassa, NoHelp::None, 2.0, 60.0f};
    REQUIRE(PlayerTakesOver(std::vector{marcurio, nearer}) == kJenassa);
    const RunToSeen level{kFaendal, NoHelp::None, 2.0, 110.0f};
    REQUIRE(PlayerTakesOver(std::vector{marcurio, level}) == kFaendal);
    REQUIRE(PlayerTakesOver(std::vector<RunToSeen>{}) == 0);
}
