// What is held in the hands made small for the time of a pair (core/HandFade.h).
#include "core/HandFade.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <limits>

using fhu::HandFade;

TEST_CASE("held things shrink in the fade's time and stay small, never quite nothing", "[handfade]")
{
    HandFade fade;
    REQUIRE(fade.Scale() == 1.0f);
    fade.Hide(true);
    REQUIRE(fade.Scale() == 1.0f);
    fade.Step(HandFade::kSeconds / 2.0f);
    REQUIRE(fade.Scale() == Catch::Approx(0.5f).margin(0.01));
    fade.Step(HandFade::kSeconds);
    REQUIRE(fade.Scale() == HandFade::kSmall);
    REQUIRE(HandFade::kSmall > 0.0f);
    fade.Step(5.0f);
    REQUIRE(fade.Scale() == HandFade::kSmall);
    REQUIRE_FALSE(fade.Whole());
}

TEST_CASE("they grow back to exactly their own size", "[handfade]")
{
    HandFade fade;
    fade.Hide(true);
    fade.Step(1.0f);
    fade.Hide(false);
    REQUIRE_FALSE(fade.Whole());
    fade.Step(HandFade::kSeconds / 2.0f);
    REQUIRE(fade.Scale() == Catch::Approx(0.5f).margin(0.01));
    fade.Step(HandFade::kSeconds);
    REQUIRE(fade.Scale() == 1.0f);
    REQUIRE(fade.Whole());
}

TEST_CASE("asked back half way, they turn round from where they are", "[handfade]")
{
    HandFade fade;
    fade.Hide(true);
    fade.Step(HandFade::kSeconds * 0.25f);
    fade.Hide(false);
    REQUIRE(fade.Scale() == Catch::Approx(0.75f).margin(0.01));
    fade.Step(HandFade::kSeconds * 0.25f);
    REQUIRE(fade.Whole());
}

TEST_CASE("a frame of no time, or of nonsense, moves nothing", "[handfade]")
{
    HandFade fade;
    fade.Hide(true);
    fade.Step(0.0f);
    fade.Step(-1.0f);
    fade.Step(std::numeric_limits<float>::quiet_NaN());
    REQUIRE(fade.Scale() == 1.0f);
}
