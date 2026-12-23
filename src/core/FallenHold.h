#pragma once
// Who has the fallen down, and what that means for raising them. The engine's
// own bleedout is one kind; a defeat mod that lays the player (Acheron:
// followers too) in an animation of its own is another, and only that mod can
// stand them up: it is asked, and answers some frames later. game/FallenHold.h
// asks the game these things. No Skyrim.

namespace fhu
{

enum class Hold
{
    None,             // on their feet, as far as we know
    Engine,           // the engine's bleedout: health stands them up, at once
    DeathAlternative, // the player alone
    Acheron,          // the player and followers alike
    ShadowOfSkyrim,   // the player alone
    Partner,          // a mod that told us so over the API (core/Partners.h), the player and followers alike
};
[[nodiscard]] const char *ToString(Hold hold) noexcept;

struct HoldSeen
{
    bool player{false};
    bool partner{false};          // a mod said over the API that they are down
    bool partnerThere{false};     // such a mod is installed
    bool partnerOver{false};      // one had them down and let go, and they have not stood since
    bool deathAlternative{false}; // its events say it has the player down
    bool acheron{false};          // its keyword is on them
    bool shadowRuns{false};       // Shadow of Skyrim is switched on
    bool shadowHolds{false};      // and has the player down
    bool bleedingOut{false};      // the engine's own state
};
// A mod before the engine: at the start of its defeat both may be true. While
// Shadow of Skyrim runs, a bleedout of the player's it does not hold is on the
// way to its blackout and is nobody's to help in. The same with a mod that
// speaks the API and has not said "down": health given from outside breaks
// such a mod (Price of Defeat, read in its source). A follower's bleedout it
// says nothing of is the engine's, as ever -- but not what is left of one it
// has let go of.
[[nodiscard]] Hold WhoHolds(const HoldSeen &seen) noexcept;

// Only the mod itself can stand them up, and it says when it has: asked first,
// the animation after its answer. Started before, the mod's own getting up
// would cut it. Not Shadow of Skyrim, which whites the screen out and moves
// the player about for two seconds.
[[nodiscard]] bool AnswersRaise(Hold hold) noexcept;

// Whether the help-up animation suits a fall of this kind. In the engine's
// bleedout the player only by our own fall (core/OwnFall.h): in any other it
// is some mod's we do not know.
[[nodiscard]] bool PairSuits(Hold hold, bool player, bool ownFall) noexcept;

// The no-recovery flag we put on a fallen follower. It is one bit, with no name
// on it: a mod that has them down after us (the API's "down", Acheron) may count
// on it for its own hold, so from then on it stays until that mod lets go of
// them, or is asked to raise them.
[[nodiscard]] bool ByAMod(Hold hold) noexcept;
struct KeptSeen
{
    bool gone{false};   // dead, or not to be found
    Hold hold{Hold::None};
    bool helped{false}; // a helper on the way or by them
    bool stays{false};  // down until the fight is over
};
[[nodiscard]] bool StaysKept(const KeptSeen &seen) noexcept;

// Whether the flag, found off, is put back. In the engine's bleedout always; a
// mod's own business while it has them -- but what we took off for a save.
[[nodiscard]] bool PutsFlagBack(Hold hold, bool offForSave) noexcept;

// A mod asked to stand them up, until it has.
struct RaiseAnswer
{
    Hold hold{Hold::None};
    float clock{0.0f};     // since it was asked
    float letGoAt{-1.0f};  // it no longer has them down
    bool lost{false};      // a partner's last word was not "up": there is no more to come
    float upAt{-1.0f};     // they are up and their own again: the animation may start
    int frames{0};         // looked at since
};
struct AnswerSeen
{
    bool holds{true};    // it has them down still
    bool saidUp{false};  // it said that they are up (Death Alternative's da_PlayerRecovered, the API's FHU_Up)
    bool awake{true};    // their AI is on: Death Alternative gives it back beside that word, not before it
};
void StepAnswer(RaiseAnswer &answer, const AnswerSeen &seen, float seconds) noexcept;

enum class Answer
{
    Waiting,
    Up,   // now is the moment
    Late, // no answer, or so long on the way up that they stand already: no animation
};
// Until it lets go they lie there still, and waiting costs little; from then
// on they are getting up by its own animation, and every moment shows.
inline constexpr float kLetGoWithin = 2.0f;
inline constexpr float kUpWithin = 0.5f;
[[nodiscard]] Answer ReadAnswer(const RaiseAnswer &answer) noexcept;

// Whether the helper, the player or a follower, is put back on the mark they
// were on when the mod was asked: for a moment only. It covers every answer of
// a mod that does answer (0.02 to 0.33 s, played); past it they go where they
// like.
inline constexpr float kKeptOnMark = 0.5f;
[[nodiscard]] bool KeepsOnMark(const RaiseAnswer &answer) noexcept;

// Whether the mod answered in time for an animation, once that can be said.
// "Lost" says nothing of it: there is no answer to come.
enum class Pace
{
    NotYet,
    InTime,
    TooLate,
};
[[nodiscard]] Pace PaceOf(const RaiseAnswer &answer) noexcept;

} // namespace fhu
