#pragma once
// The camera while the player lies down by the own fall: the game's own
// bleedout camera (it circles the player at a fixed distance and height, on a
// heading it picks at random, and reads no look input), turned by the mouse or
// the right stick. Here only the angles; game/DownCamera.h puts them into the
// game's camera. No Skyrim, no lock.

#include <cstdint>

namespace fhu
{

inline constexpr float kTwoPi = 6.28318531f;

// Radians a mouse count turns the view.
inline constexpr float kDownCameraMouseRadians = 0.0025f;
// Radians a second the stick turns it, pushed all the way.
inline constexpr float kDownCameraStickRadiansPerSecond = 2.5f;
// Less off centre than this, the stick is taken as resting.
inline constexpr float kDownCameraStickDead = 0.15f;
// How far it looks up and down: the game's own is 30 degrees down (0.52).
inline constexpr float kDownCameraPitchMin = 0.0f;   // level: lower, it is under the ground by one lying
inline constexpr float kDownCameraPitchMax = 1.40f;  // 80 degrees down

// How far from the player: the game's own is 200. A notch of the wheel moves
// it by a step; up brings it closer.
inline constexpr float kDownCameraZoomMin = 100.0f;
inline constexpr float kDownCameraZoomMax = 600.0f;
inline constexpr float kDownCameraZoomStep = 25.0f;
// By a wall: brought in to no nearer than the least, the clear distance
// found to within a few units by halving (this many asks of the game).
inline constexpr float kDownCameraPullInMin = 40.0f;
inline constexpr int kDownCameraPullInSteps = 8;
// Back out from a wall: this share of the way left, a second (smoothly).
inline constexpr float kDownCameraEaseOutRate = 6.0f;

// The game's angles: heading round the player, pitch down from level.
struct ViewAngles
{
    float heading{0.0f};
    float pitch{0.0f};
};

// What moved since the last frame. Mouse counts as the game gives them
// (y grows towards the player: down); the stick as it stands now (y up).
struct LookInput
{
    std::int32_t mouseX{0};
    std::int32_t mouseY{0};
    float stickX{0.0f};
    float stickY{0.0f};
    [[nodiscard]] bool Any() const noexcept;
};

// The game's own look settings (SkyrimPrefs.ini, [Controls]): the turns above
// are tuned at their defaults, and go with them.
inline constexpr float kGameMouseSensitivity = 0.0125f; // fMouseHeadingSensitivity
inline constexpr float kGameStickSensitivity = 0.6667f; // fGamepadHeadingSensitivity
struct LookFeel
{
    float mouse{1.0f}; // times the tuned turn
    float stick{1.0f};
    bool invertY{false}; // bInvertYValues
};
// Values that make no sense count as the defaults.
[[nodiscard]] LookFeel FeelFromGame(float mouseSensitivity, float stickSensitivity, bool invertY) noexcept;

// How far that input turns a view in one frame of `seconds`, no limits: the
// heading to the right, the pitch down.
[[nodiscard]] ViewAngles LookTurn(const LookInput &in, float seconds, const LookFeel &feel = {}) noexcept;

// The game's own look, for a camera that turns as in play (the pair's): its
// settings by their ini names, the defaults here. Read in its input scaling
// (42354 on AE) and in ThirdPersonState::HandleLookInput (50914), 2026-12-22:
// the free camera turns by counts * sensitivity * XScale * free turn speed,
// the frame time cancelled out; the body turns as fast, within 5 %. Up and
// down it is by the looking speed, as with a weapon drawn.
struct GameLook
{
    float mouse{kGameMouseSensitivity};
    float mouseX{0.02f};  // fMouseHeadingXScale
    float mouseY{0.85f};  // fMouseHeadingYScale
    float stick{kGameStickSensitivity};
    float stickX{1.0f};   // fGamepadHeadingXScale
    float stickY{0.5625f}; // fGamepadHeadingYScale
    float free{3.0f};     // fFreeRotationSpeed:Camera
    float looking{0.1f};  // fLookingSpeed:Camera
    bool invertY{false};
};
[[nodiscard]] ViewAngles GameLookTurn(const LookInput &in, float seconds, const GameLook &look) noexcept;

// The view after one frame of `seconds` with that input. Mouse and stick to
// the right turn the heading up, up looks up (the pitch down); inverted, the
// other way up.
[[nodiscard]] ViewAngles TurnDownView(ViewAngles view, const LookInput &in, float seconds,
                                      const LookFeel &feel = {}) noexcept;

// The distance after `notches` of the wheel (up positive), within the limits.
[[nodiscard]] float ZoomByWheel(float zoom, int notches) noexcept;

// Where the camera looks, from itself to the player: heading 0 is north (+y),
// turning east (+x); pitch down from level. The camera stands at the player
// less the distance along it (the game's own Update, AE 50716).
struct ViewDirection
{
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
};
[[nodiscard]] ViewDirection DownViewDirection(ViewAngles view) noexcept;

// The distance to stand at: the one wanted if nothing is in the way, or the
// furthest clear one short of it, found by halving; the least if even that is
// not clear (the game then turns the camera its own way). `blocked(zoom)`
// asks the game.
template <class Blocked>
[[nodiscard]] float ClearZoom(float wanted, Blocked &&blocked)
{
    if (wanted <= kDownCameraPullInMin || !blocked(wanted))
        return wanted;
    if (blocked(kDownCameraPullInMin))
        return kDownCameraPullInMin;
    float clear = kDownCameraPullInMin, inWall = wanted;
    for (int i = 0; i < kDownCameraPullInSteps; ++i)
    {
        const float mid = 0.5f * (clear + inWall);
        (blocked(mid) ? inWall : clear) = mid;
    }
    return clear;
}

// The distance shown after `seconds`, from the one shown towards the one to
// stand at: nearer at once (else it stands in the wall), further smoothly.
[[nodiscard]] float EaseZoom(float shown, float target, float seconds) noexcept;

} // namespace fhu
