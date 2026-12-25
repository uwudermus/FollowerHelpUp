#pragma once
// Ultimo Aliento, the player's own fall, in place of Player Self Revive (its
// way learned from the GPL fork Skyrim DBNO): a blow that would kill puts the
// player on their knees instead, with some health, free to move. Gold: they
// may stand themself by holding the help key, or be helped up; a killing
// blow there, or the gold time out, turns it red: unconscious, a ragdoll,
// only a follower can help. Red out, or no follower left standing: the blow
// that kills is let through, and whatever comes after a death (Shadow of
// Skyrim's Nemesis) has it. Game thread.

#include <cstdint>
#include <vector>

namespace fhu::game
{

// The damage hook; once, when the game's data is loaded.
void InstallPlayerFall();
// Player Self Revive or Skyrim DBNO is loaded: they do the same, ours stays off.
[[nodiscard]] bool OtherPlayerFall();
// The player is down by us (either stage), and unconscious.
[[nodiscard]] bool PlayerDownByUs();
[[nodiscard]] bool PlayerUnconscious();
// A helper stood them up: back on their feet with this share of their health.
bool StandPlayerUp(float healthShare);
// Each look, with the state lock: the clocks, the wipe, the ring. `followers`
// near the player; `helped`: somebody is at it this moment.
void StepPlayerFall(double now, const std::vector<RE::Actor *> &followers, bool helped);
// Each frame: back on the knees if something stood them, the key held.
void PlayerFallFrame(float delta);
void PlayerFallBeforeSave();
void ResetPlayerFall();

} // namespace fhu::game
