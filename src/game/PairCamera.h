#pragma once
// The camera while the player is one of a pair. In a paired animation the game
// leaves out all of the player's controls, the look among them (its input
// dispatch, 42338 on AE and 41288 on SE, asks first whether they are in one),
// so the camera stood still for the whole of a help up (the user, 2026-12-21).
// Here the mouse and the right stick turn the game's own third-person camera
// round the two: the free turn it keeps beside the player's heading
// (ThirdPersonState::freeRotation), which Animation Injector holds on while its
// pair plays. Not with True Directional Movement, which turns the camera in a
// pair by itself.

namespace fhu::game
{

// Once, after the game's data is loaded.
void InstallPairCamera();

// One frame of a pair the player is in; and its end. Game thread.
void TurnPairCamera(float seconds);
void EndPairCamera();

} // namespace fhu::game
