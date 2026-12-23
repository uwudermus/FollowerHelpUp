#pragma once
// The camera while the player lies down by the own fall. The game's own
// bleedout camera circles the player at a fixed distance and height, on a
// heading it picks at random, and reads no look input: the player could not
// look round. Here the mouse and the right stick turn it, the wheel brings it
// nearer or further, and by a wall it comes nearer instead of jumping round
// (core/DownCamera.h); what the player chose is kept for their next fall this
// session. Only while the own fall has the player down (game/OwnFall.h,
// OwnFallLying). The
// game still begins and ends that camera itself -- going down, standing up,
// first person before and after -- and every other bleedout is left alone.
// On 1.7.104, 1.6.1170 and 1.5.97 only, and not beside a defeat mod (where our
// fall never comes).

namespace fhu::game
{

// Once, after the game's data is loaded (after InstallOwnFall).
void InstallDownCamera();

// It was installed: the menu says what the camera does while down.
[[nodiscard]] bool DownCameraOn() noexcept;

} // namespace fhu::game
