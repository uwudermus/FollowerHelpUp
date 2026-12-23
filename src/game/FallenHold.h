#pragma once
// The one place that asks who has the fallen down, and that raises those whom
// a defeat mod holds (core/FallenHold.h has the rules): is down, please raise,
// is up. The mods themselves are in game/PlayerDown.h and game/Acheron.h, and
// those that speak the API in game/Partners.h. With
// the state lock held, but for HoldOf, and WatchRaiseAnswers, which takes it.

#include "core/FallenHold.h"

#include <cstdint>

namespace RE
{
class Actor;
} // namespace RE

namespace fhu::game
{

// Is down, and by whom; None for one on their feet.
[[nodiscard]] Hold HoldOf(RE::Actor *actor);

// Please raise: only for a hold that AnswersRaise(). `healthShare` is of their
// maximum, for a mod that gives the health itself (all but Acheron). False
// when it does not have them down. Asked once per raise: what it answers is
// watched from here on.
bool AskToRaise(Hold hold, RE::Actor *actor, float healthShare);

// Is up: how the mod's answer stands, with the frames looked at so far. Null
// for one nobody was asked for, or long ago.
[[nodiscard]] const RaiseAnswer *AnswerFor(std::uint32_t id);

// What became of the animation of that raise, told in the log once: the first
// word stands. Nothing for one no mod was asked for.
void NoteAnimation(std::uint32_t id, bool played, const char *why);

// Each frame, from the player's update: the answers waited for, each told in
// the log once it is there.
void WatchRaiseAnswers();

// Down by a mod that answered too late the last time: no animation for them,
// and the helper is not put by them (core/Partners.h, SlowMods).
[[nodiscard]] bool PartnerSlow(RE::Actor *fallen);
// The mod said "up" only once they stood: as slow as one that answered late.
void StoodBeforeAnswer(std::uint32_t id);

// A load or a new game. What is known of slow mods stays.
void ForgetRaiseAnswers();

} // namespace fhu::game
