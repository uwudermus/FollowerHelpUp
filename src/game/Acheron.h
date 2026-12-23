#pragma once
// Acheron (Acheron.esm, KrisV777) defeats the player, followers and NPCs
// instead of killing them, and keeps them in its own animation, not the
// engine's bleedout: no bleedout event, and health does not stand a defeated
// NPC up. It marks them with its keyword AcheronDefeated and stands them up
// with its own Acheron.RescueActor (read in its source 1.12.1, 2026-12-12;
// the author's notes on player bleedout mods).

namespace RE
{
class Actor;
} // namespace RE

namespace fhu::game
{

// Acheron.esm is loaded. After the game's data is.
[[nodiscard]] bool AcheronLoaded();

// Acheron has this actor defeated now.
[[nodiscard]] bool AcheronDefeated(RE::Actor *actor);

// Ask Acheron to stand them up (Acheron.RescueActor, through Papyrus: it runs
// a moment later). Game thread.
void AcheronRescue(RE::Actor *actor);

} // namespace fhu::game
