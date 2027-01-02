#pragma once
// Ultimo Aliento, in the game: the two stages of a follower's fall
// (core/Falls.h decides). Gold: held in the engine's bleedout by the actor's
// no-recovery flag. Red: unconscious, a ragdoll by the Paralysis value. The
// wounds are a temporary modifier on Health. All of it is taken off before
// every save and put back at the next look, so a save never holds any of it;
// the wounds themselves are a record of ours in the co-save. Game thread,
// with the state lock held.

#include "core/Falls.h"

#include <cstdint>
#include <functional>
#include <vector>

namespace fhu::game
{

// Whether the stages are on: the menu's switch, and no other mod that times deaths.
[[nodiscard]] bool FallsOn();
// Death Timer is loaded: it does the same, and ours stays off beside it.
[[nodiscard]] bool OtherDeathTimer();

// Each look, once the attempts have stepped. `attended`: whether somebody is
// by them. `raise`: stands them up with no helper to pay for it.
struct FallsLook
{
    double now{0.0};
    bool partyFighting{false};
    std::function<bool(RE::Actor *)> bleeding; // the engine's own bleedout, or ours
    std::function<bool(std::uint32_t)> attended;
    std::function<bool(RE::Actor *)> raise;
};
void StepFalls(const FallsLook &look, const std::vector<RE::Actor *> &followers);

// A helper's animation has them (game/HelpUp.cpp).
[[nodiscard]] bool InHelpersAnimation(std::uint32_t id);

// Somebody is with them, helping or on the way (game/HelpUp.cpp).
[[nodiscard]] bool Helping(std::uint32_t id);

// Whether they are down by us, and unconscious.
[[nodiscard]] bool InFall(std::uint32_t id);
[[nodiscard]] bool Unconscious(std::uint32_t id);

// Before a raise: what holds them down is let go. If they do not stand, the
// next look holds them again.
void LetFallGo(RE::Actor *actor);

// They stood: their fall is over.
void NoteFallStood(std::uint32_t id);

// Something to see to still: someone down, or a wound that is to heal.
[[nodiscard]] bool FallsBusy();

// Each frame, on the game thread: the crawling pushed on.
void CrawlFrame();

void FallsBeforeSave();
// Leaving this game: nothing is touched, the actors are on their way out.
void ResetFalls();

[[nodiscard]] Wounds &CurrentWounds();
[[nodiscard]] double GameHours();

} // namespace fhu::game
