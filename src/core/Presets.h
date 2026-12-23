#pragma once
// The difficulties of the menu's page: each is a whole set of the numbers of
// a raise (core/Settings.h, [Balance]). Which one the player is on is not
// kept anywhere: it is read from the numbers themselves, so a slider moved,
// or an ini written by hand, is no difficulty of ours, and says so. No Skyrim.

#include "core/Settings.h"

#include <array>
#include <optional>

namespace fhu
{

enum class Difficulty
{
    Easy,
    Normal, // the defaults
    Hard
};

inline constexpr std::array kDifficulties{Difficulty::Easy, Difficulty::Normal, Difficulty::Hard};

// `settings` with the numbers of that difficulty. The animations and the keys
// are no part of it and stay, as does everything outside [Balance].
[[nodiscard]] Settings WithDifficulty(Settings settings, Difficulty difficulty);

// The difficulty whose numbers these are; none: the player's own.
[[nodiscard]] std::optional<Difficulty> DifficultyOf(const Settings &settings);

} // namespace fhu
