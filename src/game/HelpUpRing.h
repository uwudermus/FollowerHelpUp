// Our own code, first written in our fork of Follower Tactics (branch overhead-probe, commit 3c461da).
#pragma once
// The ring of a help up: drawn by us over the place the fallen lies, through
// SKSE Menu Framework's HUD callback and its ImGui draw list, empty while the
// helper runs over and filling for the moment they hold by them. Without the
// framework there is no ring and everything else works. Nothing of it is in
// the save or on the actor.

#include <cstdint>
#include <string_view>

namespace RE
{
class Actor;
} // namespace RE

namespace fhu::game
{

// Once, after the game's data is loaded: registers the HUD callback.
// Without the framework, and on VR, nothing is done and nothing is drawn.
void InstallHelpUpRings();

// Each frame on the game thread, from the player's update
// (game/PlayerPulse.cpp): where each ring is on the screen, the camera and
// the point read as one consistent pair. Nothing while no ring is shown.
void ProjectHelpUpRings();

// An attempt begun for `target`: a ring over them, unless one is there
// already. One ring for a fallen, however many are helping them.
void ShowHelpUpRing(RE::Actor *target);

// Each tick while anyone is at it: the ring filled to `progress`, 0 to 1,
// and growing by `perSecond` by itself until told again.
void UpdateHelpUpRing(std::uint32_t targetId, float progress, float perSecond);

// Whether rings are drawn at all: without them there is nowhere to show a key.
[[nodiscard]] bool HelpUpRingsDrawn();

// The key to help up with, over the fallen where the full ring was: bright
// when pressing it will do, dim when the player has to come nearer first; the
// ring makes way for it. None takes it away, at once. `key` must outlive the
// ring (core/Keys.h's names do).
enum class RingKey
{
    None,
    Dim,
    Bright,
};
void KeyInHelpUpRing(std::uint32_t targetId, RingKey shown, std::string_view key = {});

// The full ring fades out for what comes after it -- the key, the animation --
// and stays out of sight; `way` false, it comes back.
void HelpUpRingMakesWay(std::uint32_t targetId, bool way);

// The time stood by them was spent on a raise that did not take: the ring
// is drawn empty again (it is never drawn going back otherwise).
void EmptyHelpUpRing(std::uint32_t targetId);

// The fallen stood: the ring closes, stays whole for a moment and goes by
// itself. One that has made way is not shown again.
void FinishHelpUpRing(std::uint32_t targetId);

// Ultimo Aliento (game/Falls.h): the ring of a fall, gold or red, with the
// seconds left of `whole`, counting down by itself while not `waits`, and
// burning (gold) or dying down (red) while `attended`.
void DressHelpUpRing(std::uint32_t targetId, bool red, float left, float whole, bool waits, bool attended);
// How large the rings are drawn; 1 is the usual.
void SetHelpUpRingSize(float size);
// Whether the key under a ring says to hold it or to press it.
void SetHelpUpRingHold(bool hold);
// Where the rings of the fallen the player does not see wait: 0 top left,
// 1 top right, 2 bottom left, 3 bottom right; margins as shares of the screen.
void SetHelpUpRingDock(int corner, float x, float y, float size);
// The fall is over and they did not stand: the ring goes at once.
void UndressHelpUpRing(std::uint32_t targetId);

// Nobody is helping them any more and they are still down: the ring goes
// at once. One that is closing is left to go by itself.
void HideHelpUpRing(std::uint32_t targetId);

// Every ring goes: a load, a new game.
void HideAllHelpUpRings();

} // namespace fhu::game
