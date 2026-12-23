// Who has the fallen down, and a defeat mod asked to stand them up (core/FallenHold.h).
#include "core/FallenHold.h"

#include <catch2/catch_test_macros.hpp>

using namespace fhu;

TEST_CASE("nobody down is nobody's", "[hold]")
{
    REQUIRE(WhoHolds({}) == Hold::None);
    REQUIRE(WhoHolds({.player = true}) == Hold::None);
}

TEST_CASE("the engine's bleedout, a follower's and the player's", "[hold]")
{
    REQUIRE(WhoHolds({.bleedingOut = true}) == Hold::Engine);
    REQUIRE(WhoHolds({.player = true, .bleedingOut = true}) == Hold::Engine);
}

TEST_CASE("a mod that has them comes before the engine", "[hold]")
{
    REQUIRE(WhoHolds({.player = true, .deathAlternative = true, .bleedingOut = true}) == Hold::DeathAlternative);
    REQUIRE(WhoHolds({.acheron = true}) == Hold::Acheron);
    REQUIRE(WhoHolds({.acheron = true, .bleedingOut = true}) == Hold::Acheron);
    REQUIRE(WhoHolds({.player = true, .acheron = true}) == Hold::Acheron);
}

TEST_CASE("Death Alternative and Shadow of Skyrim have the player alone", "[hold]")
{
    REQUIRE(WhoHolds({.deathAlternative = true}) == Hold::None);
    REQUIRE(WhoHolds({.deathAlternative = true, .shadowRuns = true, .shadowHolds = true, .bleedingOut = true}) ==
            Hold::Engine);
}

TEST_CASE("while Shadow of Skyrim runs, the player is down only when it holds them", "[hold]")
{
    REQUIRE(WhoHolds({.player = true, .shadowRuns = true, .shadowHolds = true}) == Hold::ShadowOfSkyrim);
    REQUIRE(WhoHolds({.player = true, .shadowRuns = true, .bleedingOut = true}) == Hold::None);
}

TEST_CASE("a mod that speaks the API comes before the rest", "[hold]")
{
    REQUIRE(WhoHolds({.partner = true, .partnerThere = true}) == Hold::Partner);
    REQUIRE(WhoHolds({.player = true, .partner = true, .bleedingOut = true}) == Hold::Partner);
    REQUIRE(WhoHolds({.player = true, .partner = true, .deathAlternative = true, .acheron = true}) == Hold::Partner);
}

TEST_CASE("such a mod there and silent: the player's bleedout is its own, a follower's is not", "[hold]")
{
    REQUIRE(WhoHolds({.player = true, .partnerThere = true, .bleedingOut = true}) == Hold::None);
    REQUIRE(WhoHolds({.partnerThere = true, .bleedingOut = true}) == Hold::Engine);
    REQUIRE(WhoHolds({.player = true, .partnerThere = true, .acheron = true}) == Hold::Acheron);
}

TEST_CASE("let go by such a mod and in bleedout still: nobody's to help", "[hold]")
{
    REQUIRE(WhoHolds({.partnerOver = true, .bleedingOut = true}) == Hold::None);
    REQUIRE(WhoHolds({.player = true, .partnerOver = true, .bleedingOut = true}) == Hold::None);
    REQUIRE(WhoHolds({.partner = true, .partnerOver = true, .bleedingOut = true}) == Hold::Partner);
    REQUIRE(WhoHolds({.partnerOver = true, .acheron = true}) == Hold::Acheron);
}

TEST_CASE("such a mod is asked, and its word is the answer", "[hold]")
{
    REQUIRE(AnswersRaise(Hold::Partner));
    REQUIRE(PairSuits(Hold::Partner, true, false));
    REQUIRE(PairSuits(Hold::Partner, false, false));
    RaiseAnswer answer{.hold = Hold::Partner};
    StepAnswer(answer, {.holds = true}, 0.25f);
    REQUIRE(ReadAnswer(answer) == Answer::Waiting);
    StepAnswer(answer, {.holds = false, .saidUp = true}, 0.25f);
    REQUIRE(ReadAnswer(answer) == Answer::Up);
    // Their AI still off: a moment is waited for it.
    RaiseAnswer asleep{.hold = Hold::Partner};
    StepAnswer(asleep, {.holds = false, .saidUp = true, .awake = false}, 0.25f);
    REQUIRE(ReadAnswer(asleep) == Answer::Waiting);
    StepAnswer(asleep, {.holds = false, .saidUp = true}, 0.25f);
    REQUIRE(ReadAnswer(asleep) == Answer::Up);
    // Let go with no "up" (lost, or silent): its last word, no animation, and
    // nobody is kept waiting for one.
    RaiseAnswer lost{.hold = Hold::Partner};
    StepAnswer(lost, {.holds = false}, 0.25f);
    REQUIRE(ReadAnswer(lost) == Answer::Late);
}

TEST_CASE("the helper is not kept on the mark for long", "[hold]")
{
    // Played: put back on it for the whole two seconds, the player ran on the
    // spot (2026-12-20) and a follower in a fight jerked there (2026-12-21).
    RaiseAnswer answer{.hold = Hold::Partner};
    REQUIRE(KeepsOnMark(answer));
    StepAnswer(answer, {.holds = true}, 0.5f);
    REQUIRE(KeepsOnMark(answer));
    StepAnswer(answer, {.holds = true}, 0.25f);
    REQUIRE_FALSE(KeepsOnMark(answer));
}

TEST_CASE("which falls the animation suits", "[hold]")
{
    // A follower in the engine's bleedout, the player only by our own fall.
    REQUIRE(PairSuits(Hold::Engine, false, false));
    REQUIRE(PairSuits(Hold::Engine, true, true));
    REQUIRE_FALSE(PairSuits(Hold::Engine, true, false));
    // Those that answer.
    REQUIRE(PairSuits(Hold::DeathAlternative, true, false));
    REQUIRE(PairSuits(Hold::Acheron, true, false));
    REQUIRE(PairSuits(Hold::Acheron, false, false));
    // Shadow of Skyrim as it was, and nobody who is up.
    REQUIRE_FALSE(PairSuits(Hold::ShadowOfSkyrim, true, false));
    REQUIRE_FALSE(PairSuits(Hold::None, true, true));
    REQUIRE_FALSE(PairSuits(Hold::None, false, false));
}

TEST_CASE("who is asked first and answers later", "[hold]")
{
    REQUIRE(AnswersRaise(Hold::DeathAlternative));
    REQUIRE(AnswersRaise(Hold::Acheron));
    REQUIRE_FALSE(AnswersRaise(Hold::Engine));
    REQUIRE_FALSE(AnswersRaise(Hold::ShadowOfSkyrim));
    REQUIRE_FALSE(AnswersRaise(Hold::None));
}

TEST_CASE("Acheron: letting go is the answer", "[hold]")
{
    RaiseAnswer answer{.hold = Hold::Acheron};
    REQUIRE(ReadAnswer(answer) == Answer::Waiting);
    StepAnswer(answer, {.holds = true}, 0.25f);
    REQUIRE(ReadAnswer(answer) == Answer::Waiting);
    StepAnswer(answer, {.holds = false}, 0.25f);
    REQUIRE(ReadAnswer(answer) == Answer::Up);
    REQUIRE(answer.letGoAt == 0.5f);
    REQUIRE(answer.upAt == 0.5f);
    REQUIRE(answer.frames == 2);
}

TEST_CASE("Death Alternative: let go, then its word, then their AI", "[hold]")
{
    RaiseAnswer answer{.hold = Hold::DeathAlternative};
    StepAnswer(answer, {.holds = true, .awake = false}, 0.125f);
    StepAnswer(answer, {.holds = false, .awake = false}, 0.125f);
    REQUIRE(ReadAnswer(answer) == Answer::Waiting);
    REQUIRE(answer.letGoAt == 0.25f);
    StepAnswer(answer, {.holds = false, .saidUp = true, .awake = false}, 0.125f);
    REQUIRE(ReadAnswer(answer) == Answer::Waiting);
    StepAnswer(answer, {.holds = false, .saidUp = true, .awake = true}, 0.125f);
    REQUIRE(ReadAnswer(answer) == Answer::Up);
    REQUIRE(answer.upAt == 0.5f);
}

TEST_CASE("Death Alternative: its AI given back is no answer by itself", "[hold]")
{
    RaiseAnswer answer{.hold = Hold::DeathAlternative};
    StepAnswer(answer, {.holds = false, .awake = true}, 0.125f);
    REQUIRE(ReadAnswer(answer) == Answer::Waiting);
    // A word of an earlier fall while they are held: not this raise's.
    RaiseAnswer held{.hold = Hold::DeathAlternative};
    StepAnswer(held, {.holds = true, .saidUp = true, .awake = true}, 0.125f);
    REQUIRE(ReadAnswer(held) == Answer::Waiting);
}

TEST_CASE("no answer in time: no animation", "[hold]")
{
    RaiseAnswer answer{.hold = Hold::Acheron};
    for (int i = 0; i < 8; ++i)
        StepAnswer(answer, {.holds = true}, 0.25f);
    REQUIRE(answer.clock == kLetGoWithin);
    REQUIRE(ReadAnswer(answer) == Answer::Waiting);
    StepAnswer(answer, {.holds = true}, 0.25f);
    REQUIRE(ReadAnswer(answer) == Answer::Late);
    // It comes after all: told for the log, and too late all the same.
    StepAnswer(answer, {.holds = false}, 0.25f);
    REQUIRE(answer.upAt == 2.5f);
    REQUIRE(ReadAnswer(answer) == Answer::Late);
}

TEST_CASE("let go and no word: they get up by its own way, too late to cut in", "[hold]")
{
    RaiseAnswer answer{.hold = Hold::DeathAlternative};
    StepAnswer(answer, {.holds = false}, 0.25f);
    StepAnswer(answer, {.holds = false}, 0.25f);
    StepAnswer(answer, {.holds = false}, 0.25f);
    REQUIRE(ReadAnswer(answer) == Answer::Waiting);
    StepAnswer(answer, {.holds = false}, 0.25f);
    REQUIRE(ReadAnswer(answer) == Answer::Late);
    // The ragdoll style says so once they have stood up: late still.
    StepAnswer(answer, {.holds = false, .saidUp = true}, 0.25f);
    REQUIRE(ReadAnswer(answer) == Answer::Late);
}

TEST_CASE("the first answer stands", "[hold]")
{
    RaiseAnswer answer{.hold = Hold::Acheron};
    StepAnswer(answer, {.holds = false}, 0.25f);
    StepAnswer(answer, {.holds = true}, 0.25f); // down again
    StepAnswer(answer, {.holds = false}, 0.25f);
    REQUIRE(answer.letGoAt == 0.25f);
    REQUIRE(answer.upAt == 0.25f);
    REQUIRE(ReadAnswer(answer) == Answer::Up);
}

TEST_CASE("how fast a mod answered", "[hold]")
{
    RaiseAnswer fast{.hold = Hold::Partner};
    StepAnswer(fast, {.holds = true}, 0.1f);
    REQUIRE(PaceOf(fast) == Pace::NotYet);
    StepAnswer(fast, {.holds = false, .saidUp = true}, 0.02f);
    REQUIRE(PaceOf(fast) == Pace::InTime);

    // Up, but 4 s on (way 3 of the test mod).
    RaiseAnswer upLate{.hold = Hold::Partner};
    StepAnswer(upLate, {.holds = true}, 4.0f);
    StepAnswer(upLate, {.holds = false, .saidUp = true}, 0.02f);
    REQUIRE(PaceOf(upLate) == Pace::TooLate);

    // Nothing in 2 s: too late, whatever comes after.
    RaiseAnswer silent{.hold = Hold::Partner};
    StepAnswer(silent, {.holds = true}, 1.9f);
    REQUIRE(PaceOf(silent) == Pace::NotYet);
    StepAnswer(silent, {.holds = true}, 0.2f);
    REQUIRE(PaceOf(silent) == Pace::TooLate);

    // "Lost": an answer of its own, not a slow one.
    RaiseAnswer lost{.hold = Hold::Partner};
    StepAnswer(lost, {.holds = false}, 0.02f);
    REQUIRE(PaceOf(lost) == Pace::NotYet);
    StepAnswer(lost, {.holds = false}, 3.0f);
    REQUIRE(PaceOf(lost) == Pace::NotYet);
}

TEST_CASE("a fallen follower is kept down while there is a reason", "[hold]")
{
    REQUIRE(StaysKept({.hold = Hold::Engine, .helped = true}));
    REQUIRE(StaysKept({.hold = Hold::Engine, .stays = true}));
    REQUIRE_FALSE(StaysKept({.hold = Hold::Engine}));
    // On their feet, dead or gone: no reason counts.
    REQUIRE_FALSE(StaysKept({.hold = Hold::None, .helped = true, .stays = true}));
    REQUIRE_FALSE(StaysKept({.gone = true, .hold = Hold::Engine, .helped = true, .stays = true}));
}

TEST_CASE("a mod that took over the one we keep down does not lose the flag", "[hold]")
{
    // Nobody helps and the fight is over: the mod has them still.
    REQUIRE(StaysKept({.hold = Hold::Partner}));
    REQUIRE_FALSE(StaysKept({.gone = true, .hold = Hold::Partner}));
    // Acheron sets the same flag on whoever it defeats.
    REQUIRE(StaysKept({.hold = Hold::Acheron}));
    REQUIRE(ByAMod(Hold::Partner));
    REQUIRE(ByAMod(Hold::Acheron));
    REQUIRE_FALSE(ByAMod(Hold::Engine));
    REQUIRE_FALSE(ByAMod(Hold::None));
}

TEST_CASE("the flag taken off by something else", "[hold]")
{
    REQUIRE(PutsFlagBack(Hold::Engine, false));
    REQUIRE_FALSE(PutsFlagBack(Hold::Partner, false)); // the mod stands them up
    REQUIRE(PutsFlagBack(Hold::Partner, true));        // that was us, for a save
    REQUIRE_FALSE(PutsFlagBack(Hold::Acheron, false));
    REQUIRE(PutsFlagBack(Hold::Acheron, true));
    REQUIRE_FALSE(PutsFlagBack(Hold::None, true));
}
