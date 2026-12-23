#pragma once

#include <string>

// The player down instead of dead. Vanilla Skyrim has no such state: a
// death-alternative mod puts the player down, each its own way, and stands
// them up its own way (read 2026-12-12).
//
// Supported, each tested in play alone:
// - Death Alternative - Your Money or Your Life (daymoyl.esm): its mod events.
//   Its player lies in an animation with full health, not the engine's
//   bleedout, so only its own event stands them up.
// - Acheron (Acheron.esm): game/Acheron.h, followers too.
// - Shadow of Skyrim (Shadow of Skyrim.esp): health held at or below nothing.
// PlayerDown() and RaisePlayer() are Death Alternative's alone; who holds the
// fallen, whoever it is, is asked of game/FallenHold.h.

#include <vector>

namespace fhu::game
{

// Listen to every source. Once, when the game's data is loaded.
void InstallPlayerDown();

// A death-alternative mod this mod supports, whether it is in this load
// order, and what to set in it (for the menu's Status page).
struct DefeatMod
{
    const char *name;
    const char *plugin;
    const char *advice;
    bool loaded{false};
};
// Every supported one, in a fixed order; `loaded` is settled when the game's
// data is loaded (InstallPlayerDown). Any thread after that.
[[nodiscard]] const std::vector<DefeatMod> &SupportedDefeatMods() noexcept;
// Any of them is loaded: the player can be down at all.
[[nodiscard]] bool AnyDefeatModLoaded() noexcept;

// Forget what was heard: a load or a new game. The sources start over.
void ForgetPlayerDown();

// A source has the player down now; Death Alternative's word lapses after a
// few seconds of silence. Any thread.
[[nodiscard]] bool PlayerDown();

// While the game is paused: the wait for word from the mod that has the
// player down stands still too (game/PlayTime.cpp says so each look).
void HoldPlayerDownClock();

// Shadow of Skyrim (Shadow of Skyrim.esp, Syclonix) holds the player down
// with their health at or below nothing for its window (6 s, or 36 s while a
// follower stands), and stands them up itself within half a second of their
// health going above nothing (read in its scripts 1.3.4; the hold seen in
// play 2026-12-12, not the engine's bleedout). So a raise restores health,
// and this says the player is down by it and will stand a moment after.
[[nodiscard]] bool ShadowOfSkyrimHolds();
// Its quest runs: the mod is switched on.
[[nodiscard]] bool ShadowOfSkyrimRunning();
// Its plugin is in the load order, its quest running or not.
[[nodiscard]] bool ShadowOfSkyrimLoaded();
// What its quest's state reads, for the log: empty when the mod is not
// loaded. ShadowOfSkyrimRunning() asks CommonLib's IsRunning(), which says
// yes for a stopped quest too; whether its quest is enabled whenever it
// holds the player is to be seen in play before asking that instead.
[[nodiscard]] std::string ShadowOfSkyrimQuestState();

// Ask the source that has the player down to stand them up, with this share
// of their maximum health. False when no source has them down. Game thread.
bool RaisePlayer(float healthShare);

// Death Alternative has said that the player is up since it was last asked to
// raise them (da_PlayerRecovered): its own getting up is begun and nothing of
// it is to come. In its ragdoll style, only once they have stood up by that.
[[nodiscard]] bool DeathAlternativeSaidUp() noexcept;

} // namespace fhu::game
