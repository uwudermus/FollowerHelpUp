#pragma once
// The API for other mods' authors, case B: our fall, their consequence
// (core/Outcomes.h has the rules, MODDING.md the contract). Each look says
// FHU_Fell and FHU_Rose of the player and the followers about; a mod may take
// a follower's fall (FHU_Take), and our helpers let go of them. The player's
// lost fall and its taker are game/OwnFall.h's (FHU_Defeat).
//
// The looks and the takes are on the game thread with the state lock held, as
// the tick is. The listener only notes a take, under a small lock of its own.

#include "core/Outcomes.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace RE
{
class Actor;
class PlayerCharacter;
} // namespace RE

namespace fhu::game
{

// A mod said FHU_Take of a follower. Any thread: noted, done at the next look.
void HearFollowerTake(std::uint32_t id, std::string_view mod);

// The engine says they went into bleedout. Any thread: noted, and at the next
// look a taken fall of theirs is over (core/Outcomes.h, FellAgain).
void HearBleedout(std::uint32_t id);

// Each look, before anyone is chosen to help: the bleedouts heard since, then
// the takes heard since, are done.
// A fall of ours is the mod's from now on; one that is not is refused, in the
// log. Returned: those taken, for the caller to let its help-ups go.
struct TakenFall
{
    std::uint32_t id{0};
    std::string mod;
};
[[nodiscard]] std::vector<TakenFall> TakeFollowers();

// Each look, after the help-ups have stepped: who fell and who rose, told.
void LookOutcomes(RE::PlayerCharacter *player, const std::vector<RE::Actor *> &followers, double now);

// We raised them, or saw them healed or the fight won (core/Outcomes.h).
void NoteRose(std::uint32_t id, RoseHow how);

// Taken by a mod: nobody of ours goes to them.
[[nodiscard]] bool FallTaken(std::uint32_t id);

// A fall of ours is still lying: the tick looks on, to tell how it ends.
[[nodiscard]] bool OutcomesPending();

// The player's fall is lost: FHU_Defeat is its end, no Rose after it.
void EndPlayerFall();

// A game loaded or begun.
void ForgetOutcomes();

} // namespace fhu::game
