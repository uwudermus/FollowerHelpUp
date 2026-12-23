#include "core/Presets.h"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using namespace fhu;

TEST_CASE("presets: Normal is the defaults")
{
    Settings changed;
    changed.holdSeconds = 9.0;
    changed.fallWaitSeconds = 60.0;
    changed.raisesPerFight = 0;
    changed.stayDown = false;
    CHECK(WithDifficulty(changed, Difficulty::Normal) == Settings{});
    CHECK(DifficultyOf(Settings{}) == Difficulty::Normal);
}

TEST_CASE("presets: each is read back from its own numbers")
{
    for (const Difficulty difficulty : kDifficulties)
        CHECK(DifficultyOf(WithDifficulty({}, difficulty)) == difficulty);
}

TEST_CASE("presets: one is picked over another whole, nothing of the last is left")
{
    for (const Difficulty first : kDifficulties)
        for (const Difficulty second : kDifficulties)
            CHECK(WithDifficulty(WithDifficulty({}, first), second) == WithDifficulty({}, second));
}

TEST_CASE("presets: Easy is easier than Normal in every number, and Hard harder")
{
    const Settings easy = WithDifficulty({}, Difficulty::Easy);
    const Settings normal;
    const Settings hard = WithDifficulty({}, Difficulty::Hard);
    const auto harder = [](const Settings &a, const Settings &b) {
        CHECK(a.holdSeconds < b.holdSeconds);
        CHECK(a.raiseHealthPercent > b.raiseHealthPercent);
        CHECK(a.staminaCostPercent < b.staminaCostPercent);
        CHECK(a.coverPercent > b.coverPercent);
        CHECK(a.retreatHealthPercent < b.retreatHealthPercent);
        CHECK(a.restSeconds < b.restSeconds);
        CHECK(a.fallWaitSeconds > b.fallWaitSeconds);
    };
    harder(easy, normal);
    harder(normal, hard);
    CHECK(easy.raisesPerFight == 0); // no limit
    CHECK(normal.raisesPerFight == 3);
    CHECK(hard.raisesPerFight == 1);
    CHECK_FALSE(easy.stayDown);
    CHECK(normal.stayDown);
    CHECK(hard.stayDown);
}

TEST_CASE("presets: the animations, the keys and the rest of the ini are left alone, and do not count")
{
    Settings own;
    own.animations = false;
    own.helpKey = KeyNamed("V");
    own.helpButton = 0;
    own.defaultRunDistance = 640.0f;
    own.logLevel = "debug";
    const Settings hard = WithDifficulty(own, Difficulty::Hard);
    CHECK_FALSE(hard.animations);
    CHECK(hard.helpKey == KeyNamed("V"));
    CHECK(hard.helpButton == 0);
    CHECK(hard.defaultRunDistance == 640.0f);
    CHECK(hard.logLevel == "debug");
    CHECK(DifficultyOf(hard) == Difficulty::Hard);
}

TEST_CASE("presets: any one number of the player's own makes it none of ours")
{
    const auto none = [](auto change) {
        for (const Difficulty difficulty : kDifficulties)
        {
            Settings settings = WithDifficulty({}, difficulty);
            change(settings);
            CHECK_FALSE(DifficultyOf(settings).has_value());
        }
    };
    none([](Settings &s) { s.holdSeconds += 0.5; });
    none([](Settings &s) { s.raiseHealthPercent += 1.0f; });
    none([](Settings &s) { s.staminaCostPercent += 1.0f; });
    none([](Settings &s) { s.coverPercent += 1.0f; });
    none([](Settings &s) { s.retreatHealthPercent += 1.0f; });
    none([](Settings &s) { s.restSeconds += 0.5; });
    none([](Settings &s) { s.raisesPerFight += 1; });
    none([](Settings &s) { s.stayDown = !s.stayDown; });
    none([](Settings &s) { s.fallWaitSeconds += 1.0; });
}

TEST_CASE("presets: each is still itself once written to the balance file and read back, with no notes")
{
    for (const Difficulty difficulty : kDifficulties)
    {
        std::vector<std::string> notes;
        const Settings back = ParseBalanceOver({}, WithBalance("", WithDifficulty({}, difficulty)), notes);
        CHECK(notes.empty());
        CHECK(DifficultyOf(back) == difficulty);
    }
}
