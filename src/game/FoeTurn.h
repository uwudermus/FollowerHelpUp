#pragma once
// The fallen are no body to be robbed, and the enemies of the player's fall
// turn to the followers with their weapons out (asked by the user
// 2026-12-20). Game thread.
//
// Why they put their weapons away (read on 1.6.1170, 2026-12-20): an enemy
// whose target is further than 384 goes to get a weapon if one is to be had
// (the combat AI's Acquire Weapon, 47583), from the bodies around them too
// (47587), and the search (18327) takes one "essential down" for a body. It
// puts their own weapon away and walks them to whoever has the better one
// (47591): to the downed player, into them, and after them once they are up.
// The search passes over a reference with the record flag No AI Acquire.

#include <cstdint>
#include <vector>

namespace RE
{
class Actor;
class PlayerCharacter;
}

namespace fhu::game
{

// While `fallen` is down: No AI Acquire on them. Asked again each frame or
// look. In memory alone; off again by LetFallenGo, when they are up, before a
// save and before a load.
void KeepFallen(RE::Actor *fallen);
// Those kept who are not in `stillDown` any more are let go.
void LetRaisedGo(const std::vector<RE::Actor *> &stillDown);
void LetFallenGo(const char *why);
void LetFallenGo(std::uint32_t id, const char *why); // the one alone
[[nodiscard]] bool KeepingFallen();

// The player has just fallen, and each look while they are down: an enemy of
// the fall on nobody, or on one who is down, is turned to the nearest of the
// player's side on their feet. Nobody is told to draw: an enemy caught as they
// put one weapon away (to take another, the engine's own doing) and told to
// draw is stuck for good with it raised (five told, played 2026-12-20: four
// never struck again, the fifth read as attacking without end).
void TurnFoes(RE::PlayerCharacter *player, const std::vector<RE::ActorHandle> &foes,
              const std::vector<RE::Actor *> &followers);

} // namespace fhu::game
