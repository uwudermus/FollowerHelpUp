// When a finished pair is let go by us (core/PairEnd.h).
#include "core/PairEnd.h"

#include <catch2/catch_test_macros.hpp>

using namespace fhu;

TEST_CASE("the event that ends a pair is named after the one that began it", "[pair]")
{
    REQUIRE(PairExitEvent("FHUP_HelpUpFront") == "AI_FollowerHelpUp_FHUP_PairFront_Exit");
    REQUIRE(PairExitEvent("FHUP_HelpUpRightCombat2") == "AI_FollowerHelpUp_FHUP_PairRightCombat2_Exit");
    REQUIRE(PairExitEvent("somethingElse").empty());
}

TEST_CASE("where Animation Injector ends its pairs, ours comes only well after its own", "[pair]")
{
    // 1.6.1170: the pair is over 0.41 to 0.50 s after the exit (81 of 81).
    const float exit = 2.117f;
    REQUIRE_FALSE(LetPairGo(exit, exit, true));
    REQUIRE_FALSE(LetPairGo(exit + 0.5f, exit, true));
    REQUIRE(LetPairGo(exit + kPairOverdue, exit, true));
}

TEST_CASE("Animation Injector ends its pairs itself on Skyrim 1.6 alone", "[pair]")
{
    // 1.7.104: 7 of 7 pairs not let go, and both stood frozen for the 0.8 s
    // ours was waiting (seen in play 2026-12-22).
    REQUIRE(InjectorEndsPairs(1, 6));
    REQUIRE_FALSE(InjectorEndsPairs(1, 5));
    REQUIRE_FALSE(InjectorEndsPairs(1, 7));
}

TEST_CASE("on Skyrim 1.7 no pair is held to within 0.2 s of its clip's end", "[pair]")
{
    // The short front clip, 0.05 s by the XML: let go sooner there, on 1.7 alone.
    REQUIRE(PairExitAt(1.967f, 0.05f, 1, 7) == 1.967f - 0.2f);
    REQUIRE(PairExitAt(1.967f, 0.05f, 1, 6) == 1.967f - 0.05f);
    REQUIRE(PairExitAt(1.967f, 0.05f, 1, 5) == 1.967f - 0.05f);
    // Those let go sooner than that anyway stay as they are.
    REQUIRE(PairExitAt(2.367f, 0.25f, 1, 7) == 2.367f - 0.25f);
    REQUIRE(PairExitAt(3.167f, 0.55f, 1, 7) == 3.167f - 0.55f);
}

TEST_CASE("where it does not, ours comes on the exit's own time", "[pair]")
{
    const float exit = 2.117f;
    REQUIRE_FALSE(LetPairGo(exit - 0.02f, exit, false));
    REQUIRE(LetPairGo(exit, exit, false));
}
