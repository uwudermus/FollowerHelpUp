// The camera while the player is down, turned by the mouse or the stick
// (core/DownCamera.h).
#include "core/DownCamera.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace fhu;
using Catch::Matchers::WithinAbs;

TEST_CASE("down camera: no input leaves the view as it is", "[down-camera]")
{
    const ViewAngles view = TurnDownView({1.0f, 0.5f}, {}, 0.016f);
    REQUIRE_THAT(view.heading, WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(view.pitch, WithinAbs(0.5, 1e-6));
}

TEST_CASE("down camera: the mouse turns it by its counts", "[down-camera]")
{
    LookInput in;
    in.mouseX = 100;
    in.mouseY = -40; // moved away from the player: up
    const ViewAngles view = TurnDownView({1.0f, 0.5f}, in, 0.016f);
    REQUIRE_THAT(view.heading, WithinAbs(1.0 + 100 * kDownCameraMouseRadians, 1e-5));
    REQUIRE_THAT(view.pitch, WithinAbs(0.5 - 40 * kDownCameraMouseRadians, 1e-5));
}

TEST_CASE("down camera: the stick turns it by its deflection and the time", "[down-camera]")
{
    LookInput in;
    in.stickX = -1.0f;
    in.stickY = 0.5f; // pushed up: look up
    const ViewAngles view = TurnDownView({1.0f, 0.5f}, in, 0.1f);
    REQUIRE_THAT(view.heading, WithinAbs(1.0 - kDownCameraStickRadiansPerSecond * 0.1, 1e-5));
    REQUIRE_THAT(view.pitch, WithinAbs(0.5 - 0.5 * kDownCameraStickRadiansPerSecond * 0.1, 1e-5));
}

TEST_CASE("down camera: the pitch stays between its limits", "[down-camera]")
{
    LookInput up;
    up.mouseY = -100000;
    REQUIRE_THAT(TurnDownView({0.0f, 0.5f}, up, 0.016f).pitch, WithinAbs(kDownCameraPitchMin, 1e-6));
    LookInput down;
    down.mouseY = 100000;
    REQUIRE_THAT(TurnDownView({0.0f, 0.5f}, down, 0.016f).pitch, WithinAbs(kDownCameraPitchMax, 1e-6));
}

TEST_CASE("down camera: the heading wraps round a full turn", "[down-camera]")
{
    LookInput in;
    in.stickX = 1.0f;
    const ViewAngles view = TurnDownView({6.2f, 0.5f}, in, 1.0f);
    REQUIRE(view.heading >= 0.0f);
    REQUIRE(view.heading < kTwoPi);
    REQUIRE_THAT(view.heading, WithinAbs(6.2 + kDownCameraStickRadiansPerSecond - kTwoPi, 1e-4));
}

TEST_CASE("down camera: a stick barely off centre does nothing", "[down-camera]")
{
    LookInput in;
    in.stickX = 0.1f;
    in.stickY = -0.1f;
    const ViewAngles view = TurnDownView({1.0f, 0.5f}, in, 0.1f);
    REQUIRE_THAT(view.heading, WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(view.pitch, WithinAbs(0.5, 1e-6));
}

TEST_CASE("down camera: the wheel brings it closer up and sends it off down, within limits", "[down-camera]")
{
    REQUIRE_THAT(ZoomByWheel(200.0f, 1), WithinAbs(200.0 - kDownCameraZoomStep, 1e-5));
    REQUIRE_THAT(ZoomByWheel(200.0f, -2), WithinAbs(200.0 + 2 * kDownCameraZoomStep, 1e-5));
    REQUIRE_THAT(ZoomByWheel(200.0f, 1000), WithinAbs(kDownCameraZoomMin, 1e-5));
    REQUIRE_THAT(ZoomByWheel(200.0f, -1000), WithinAbs(kDownCameraZoomMax, 1e-5));
    REQUIRE_THAT(ZoomByWheel(200.0f, 0), WithinAbs(200.0, 1e-5));
}

TEST_CASE("down camera: it looks along its heading, down by its pitch", "[down-camera]")
{
    const ViewDirection north = DownViewDirection({0.0f, 0.0f});
    REQUIRE_THAT(north.x, WithinAbs(0.0, 1e-5));
    REQUIRE_THAT(north.y, WithinAbs(1.0, 1e-5));
    REQUIRE_THAT(north.z, WithinAbs(0.0, 1e-5));
    const ViewDirection eastDown = DownViewDirection({kTwoPi / 4.0f, kTwoPi / 12.0f}); // 90, 30 down
    REQUIRE_THAT(eastDown.x, WithinAbs(0.8660254, 1e-5));
    REQUIRE_THAT(eastDown.y, WithinAbs(0.0, 1e-5));
    REQUIRE_THAT(eastDown.z, WithinAbs(-0.5, 1e-5));
}

TEST_CASE("down camera: by a wall it comes closer instead of turning away", "[down-camera]")
{
    // Clear from 150 in: as near the wall as a few units, on the clear side.
    const auto wall = [](float zoom) { return zoom > 150.0f; };
    const float zoom = ClearZoom(400.0f, wall);
    REQUIRE(zoom <= 150.0f);
    REQUIRE(zoom > 150.0f - 3.0f);
    // Moving along the wall moves it smoothly: no steps between near distances.
    const float a = ClearZoom(600.0f, [](float z) { return z > 333.0f; });
    const float b = ClearZoom(600.0f, [](float z) { return z > 340.0f; });
    REQUIRE(b - a > 4.0f);
    REQUIRE(b - a < 10.0f);
    // Clear at once: as wanted.
    REQUIRE_THAT(ClearZoom(400.0f, [](float) { return false; }), WithinAbs(400.0, 1e-5));
    // Never clear: the nearest it goes, for the game to try its own way.
    REQUIRE_THAT(ClearZoom(400.0f, [](float) { return true; }), WithinAbs(kDownCameraPullInMin, 1e-5));
}

TEST_CASE("down camera: it comes in at once and goes back out smoothly", "[down-camera]")
{
    // In: at once, or it would stand in the wall.
    REQUIRE_THAT(EaseZoom(400.0f, 150.0f, 0.016f), WithinAbs(150.0, 1e-5));
    // Out: part of the way each frame, all of it in the end.
    const float step = EaseZoom(150.0f, 400.0f, 0.016f);
    REQUIRE(step > 150.0f);
    REQUIRE(step < 200.0f);
    float zoom = 150.0f;
    for (int i = 0; i < 200; ++i)
        zoom = EaseZoom(zoom, 400.0f, 0.016f);
    REQUIRE_THAT(zoom, WithinAbs(400.0, 0.5));
    // No time, no move.
    REQUIRE_THAT(EaseZoom(150.0f, 400.0f, 0.0f), WithinAbs(150.0, 1e-5));
}

TEST_CASE("down camera: the game's look sensitivity and invert-Y are followed", "[down-camera]")
{
    // The game's defaults: as tuned.
    const LookFeel plain = FeelFromGame(kGameMouseSensitivity, kGameStickSensitivity, false);
    REQUIRE_THAT(plain.mouse, WithinAbs(1.0, 1e-5));
    REQUIRE_THAT(plain.stick, WithinAbs(1.0, 1e-5));
    // Twice the game's sensitivity turns twice as far.
    LookInput in;
    in.mouseX = 100;
    in.mouseY = 40;
    in.stickX = 1.0f;
    const LookFeel fast = FeelFromGame(2.0f * kGameMouseSensitivity, 2.0f * kGameStickSensitivity, false);
    const ViewAngles twice = TurnDownView({1.0f, 0.5f}, in, 0.1f, fast);
    REQUIRE_THAT(twice.heading,
                 WithinAbs(1.0 + 2 * (100 * kDownCameraMouseRadians + kDownCameraStickRadiansPerSecond * 0.1), 1e-4));
    REQUIRE_THAT(twice.pitch, WithinAbs(0.5 + 2 * 40 * kDownCameraMouseRadians, 1e-4));
    // Inverted: the mouse towards the player looks up.
    const ViewAngles inverted = TurnDownView({1.0f, 0.5f}, in, 0.1f, FeelFromGame(kGameMouseSensitivity, kGameStickSensitivity, true));
    REQUIRE_THAT(inverted.pitch, WithinAbs(0.5 - 40 * kDownCameraMouseRadians, 1e-4));
    // Nonsense in the ini: as tuned.
    const LookFeel odd = FeelFromGame(0.0f, -1.0f, false);
    REQUIRE_THAT(odd.mouse, WithinAbs(1.0, 1e-5));
    REQUIRE_THAT(odd.stick, WithinAbs(1.0, 1e-5));
}

TEST_CASE("down camera: any input at all is told", "[down-camera]")
{
    REQUIRE_FALSE(LookInput{}.Any());
    LookInput mouse;
    mouse.mouseX = 1;
    REQUIRE(mouse.Any());
    LookInput stick;
    stick.stickY = 0.5f;
    REQUIRE(stick.Any());
    LookInput dead;
    dead.stickX = 0.1f;
    REQUIRE_FALSE(dead.Any());
}

TEST_CASE("a look alone, for a camera with limits of its own: right and down, no wrap", "[down-camera]")
{
    LookInput in;
    in.mouseX = -4000;
    in.mouseY = 100;
    in.stickX = 0.5f;
    const ViewAngles turn = LookTurn(in, 0.1f);
    REQUIRE_THAT(turn.heading,
                 WithinAbs(-4000 * kDownCameraMouseRadians + 0.5 * kDownCameraStickRadiansPerSecond * 0.1, 1e-4));
    REQUIRE_THAT(turn.pitch, WithinAbs(100 * kDownCameraMouseRadians, 1e-5));
    REQUIRE_THAT(LookTurn(in, 0.1f, {1.0f, 1.0f, true}).pitch, WithinAbs(-100 * kDownCameraMouseRadians, 1e-5));
}

TEST_CASE("the game's own look: what its mouse and stick settings turn the free camera by", "[down-camera]")
{
    // The defaults: 0.0125 * 0.02 * 3 to the side, 0.0125 * 0.85 * 0.1 up and down.
    LookInput in;
    in.mouseX = 1000;
    in.mouseY = -100;
    const ViewAngles turn = GameLookTurn(in, 0.016f, {});
    REQUIRE_THAT(turn.heading, WithinAbs(0.75, 1e-4));
    REQUIRE_THAT(turn.pitch, WithinAbs(-0.10625, 1e-4));
    // The mouse goes by its counts, however long the frame.
    REQUIRE_THAT(GameLookTurn(in, 0.1f, {}).heading, WithinAbs(turn.heading, 1e-6));
    // Twice the sensitivity, twice as far; inverted, the other way up.
    GameLook fast;
    fast.mouse *= 2.0f;
    fast.invertY = true;
    REQUIRE_THAT(GameLookTurn(in, 0.016f, fast).heading, WithinAbs(1.5, 1e-4));
    REQUIRE_THAT(GameLookTurn(in, 0.016f, fast).pitch, WithinAbs(0.2125, 1e-4));

    LookInput stick;
    stick.stickX = 1.0f;
    stick.stickY = 1.0f; // up
    REQUIRE_THAT(GameLookTurn(stick, 0.5f, {}).heading, WithinAbs(0.6667 * 3.0 * 0.5, 1e-4));
    REQUIRE_THAT(GameLookTurn(stick, 0.5f, {}).pitch, WithinAbs(-0.6667 * 0.5625 * 3.0 * 0.5, 1e-4));
    stick.stickX = 0.1f; // at rest
    REQUIRE_THAT(GameLookTurn(stick, 0.5f, {}).heading, WithinAbs(0.0, 1e-6));
}
