#pragma once
// How a follower runs to the fallen: chosen for each run by itself (the user,
// 2026-12-20), and what keeps them running.

#include <cstdint>
#include <string_view>

namespace RE
{
class Actor;
}

namespace fhu::game
{

enum class RunMode : std::uint8_t
{
    StopCombat = 1,   // as 0.4.0: the area, and the order out of combat where it sticks; any AE version not read (ReadHere)
    IgnoreCombat = 2, // another mod holds their combat style: none of ours; the order, in combat, their combat AI muted
    RunnerStyle = 3   // everybody else: our combat area, with a combat style that runs
};

// Decided as a run begins, and what it was decided to be. IgnoreCombat where
// Fight With Me is loaded (it takes whatever style their combat controller
// holds for their own, builds its own on it and may put it back: ours must
// never be there), or where the controller holds a style that is not the one
// the engine would give them. The order is to the player alone: such a one
// goes to another follower by the area alone, the run cleared. Game thread.
RunMode ChooseRunMode(RE::Actor *helper);
[[nodiscard]] RunMode RunModeOf(const RE::Actor *helper);
[[nodiscard]] std::string_view ToString(RunMode mode);
// Whether this is a version of the game the engine's calls and fields used
// here were read on: 1.7.104, 1.6.1170 or 1.5.97.
[[nodiscard]] bool ReadHere();

// Under the order. Whether the helper's combat AI runs although they are told to
// ignore combat; KeepMuted stops it again by the engine's own call. The
// engine does it once, as the package becomes current (39181), and starts it
// again as the package goes: nothing is muted that it would not unmute.
void KeepMuted(RE::Actor *helper);
// Once the order is over: a combat AI left muted would stand for good. True
// when it was, and is running again.
bool UnmuteIfLeft(RE::Actor *helper);

// RunnerStyle. The helper fights by a copy of their own style that hardly
// strikes, shoots, casts, blocks, dodges, circles or falls back. Put on the
// reference (the engine asks there before the package and the record, which
// stays as it is: Follower Tactics tunes that one) and on their combat
// controller. Asked again each look; taken off at the end of the run, and
// before a save.
bool KeepRunnerStyle(RE::Actor *helper);
void ReleaseRunnerStyle(RE::Actor *helper);
void ReleaseAllRunnerStyles();
[[nodiscard]] bool RunnerStyleOn(const RE::Actor *helper);
void ForgetRunnerStyles(); // a load: the actors are on their way out

// Nothing to hold a helper up on the way to the fallen, asked again each
// look: an attack they are stuck in is ended and the shield lowered, and
// while it is on their animations take no stagger, no block, no bash and no
// dodge (the events are dropped before the graph: InstallRunFilter, once, as
// the game's data is loaded). Off as they arrive: by the fallen they fight as
// ever.
void InstallRunFilter();
void KeepRunClear(RE::Actor *helper);
void EndRunClear(std::uint32_t helperId);
void EndAllRunClear();

// A helper on their way to the fallen: NoteRun each look, EndRun one line in the
// log of how far they came.
void NoteRun(RE::Actor *helper, float distance, double now);
void EndRun(RE::Actor *helper, std::uint32_t helperId, const char *how, double now);
void ForgetRuns();

} // namespace fhu::game
