#include "core/FallenHold.h"

namespace fhu
{

const char *ToString(Hold hold) noexcept
{
    switch (hold)
    {
    case Hold::Engine:
        return "the engine's bleedout";
    case Hold::DeathAlternative:
        return "Death Alternative";
    case Hold::Acheron:
        return "Acheron";
    case Hold::ShadowOfSkyrim:
        return "Shadow of Skyrim";
    case Hold::Partner:
        return "a connected mod";
    default:
        return "nobody";
    }
}

Hold WhoHolds(const HoldSeen &seen) noexcept
{
    if (seen.partner)
        return Hold::Partner;
    if (seen.player && seen.deathAlternative)
        return Hold::DeathAlternative;
    if (seen.acheron)
        return Hold::Acheron;
    if (seen.player && seen.shadowRuns)
        return seen.shadowHolds ? Hold::ShadowOfSkyrim : Hold::None;
    if (seen.partnerOver || (seen.player && seen.partnerThere))
        return Hold::None;
    return seen.bleedingOut ? Hold::Engine : Hold::None;
}

bool AnswersRaise(Hold hold) noexcept
{
    return hold == Hold::DeathAlternative || hold == Hold::Acheron || hold == Hold::Partner;
}

bool PairSuits(Hold hold, bool player, bool ownFall) noexcept
{
    return AnswersRaise(hold) || (hold == Hold::Engine && (!player || ownFall));
}

bool ByAMod(Hold hold) noexcept
{
    return hold != Hold::None && hold != Hold::Engine;
}

bool StaysKept(const KeptSeen &seen) noexcept
{
    if (seen.gone || seen.hold == Hold::None)
        return false;
    return ByAMod(seen.hold) || seen.helped || seen.stays;
}

bool PutsFlagBack(Hold hold, bool offForSave) noexcept
{
    return hold == Hold::Engine || (ByAMod(hold) && offForSave);
}

void StepAnswer(RaiseAnswer &answer, const AnswerSeen &seen, float seconds) noexcept
{
    answer.clock += seconds;
    ++answer.frames;
    if (seen.holds)
        return;
    if (answer.letGoAt < 0.0f)
    {
        answer.letGoAt = answer.clock;
        answer.lost = answer.hold == Hold::Partner && !seen.saidUp;
    }
    if (answer.upAt < 0.0f && seen.awake && (answer.hold == Hold::Acheron || seen.saidUp))
        answer.upAt = answer.clock;
}

Answer ReadAnswer(const RaiseAnswer &answer) noexcept
{
    const float letGo = answer.letGoAt >= 0.0f ? answer.letGoAt : answer.clock;
    if (letGo > kLetGoWithin || answer.lost)
        return Answer::Late;
    if (answer.letGoAt < 0.0f)
        return Answer::Waiting;
    const float up = answer.upAt >= 0.0f ? answer.upAt : answer.clock;
    if (up - letGo > kUpWithin)
        return Answer::Late;
    return answer.upAt >= 0.0f ? Answer::Up : Answer::Waiting;
}

Pace PaceOf(const RaiseAnswer &answer) noexcept
{
    if (answer.lost)
        return Pace::NotYet;
    if (answer.upAt >= 0.0f)
        return ReadAnswer(answer) == Answer::Up ? Pace::InTime : Pace::TooLate;
    return ReadAnswer(answer) == Answer::Late ? Pace::TooLate : Pace::NotYet;
}

bool KeepsOnMark(const RaiseAnswer &answer) noexcept
{
    return answer.clock <= kKeptOnMark;
}

} // namespace fhu
