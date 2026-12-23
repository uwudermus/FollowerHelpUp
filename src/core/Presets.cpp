#include "core/Presets.h"

namespace fhu
{

Settings WithDifficulty(Settings settings, Difficulty difficulty)
{
    Settings numbers; // Normal
    switch (difficulty)
    {
    case Difficulty::Easy:
        numbers.holdSeconds = 2.0;
        numbers.raiseHealthPercent = 50.0f;
        numbers.staminaCostPercent = 15.0f;
        numbers.coverPercent = 75.0f;
        numbers.retreatHealthPercent = 10.0f;
        numbers.restSeconds = 3.0;
        numbers.raisesPerFight = 0;
        numbers.stayDown = false;
        numbers.fallWaitSeconds = 40.0;
        break;
    case Difficulty::Normal:
        break;
    case Difficulty::Hard:
        numbers.holdSeconds = 5.0;
        numbers.raiseHealthPercent = 20.0f;
        numbers.staminaCostPercent = 50.0f;
        numbers.coverPercent = 25.0f;
        numbers.retreatHealthPercent = 40.0f;
        numbers.restSeconds = 10.0;
        numbers.raisesPerFight = 1;
        numbers.stayDown = true;
        numbers.fallWaitSeconds = 12.0;
        break;
    }
    // Kept in the same section of the file, but the player's, not a difficulty's.
    numbers.animations = settings.animations;
    numbers.helpKey = settings.helpKey;
    numbers.helpButton = settings.helpButton;
    CopyBalance(settings, numbers);
    return settings;
}

std::optional<Difficulty> DifficultyOf(const Settings &settings)
{
    for (const Difficulty difficulty : kDifficulties)
        if (WithDifficulty(settings, difficulty) == settings)
            return difficulty;
    return std::nullopt;
}

} // namespace fhu
