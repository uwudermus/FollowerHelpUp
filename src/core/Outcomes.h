#pragma once
// The API for other mods' authors, case B: our fall, their consequence. We say
// when a fall of ours begins and how it ended, by SKSE mod events with the
// fallen as the sender (MODDING.md, "Consequences"); an injury or a death is
// the other mod's. This is which falls are ours and what is said of them, one
// ending per fall; game/Outcomes.h looks at the game. No Skyrim, no lock.

#include "core/Ids.h"

#include <cstdint>
#include <span>
#include <vector>

namespace fhu
{

// How they stood up, as FHU_Rose says it (its string argument). The words are
// the API's: never to change once released.
enum class RoseHow : std::uint8_t
{
    Self,   // the engine stood them up: anything we did not do
    Helper, // a helper held by them and raised them
    Healed, // healed past the mark while held (the player only)
    Won,    // the fight was won while they lay there (the player only)
};
[[nodiscard]] const char *Word(RoseHow how) noexcept;

// One actor at one look: the player and the followers about.
struct FallLook
{
    ActorId id{0};
    bool down{false}; // lying, by anyone's hold
    bool ours{false}; // and the fall is ours (game/Outcomes.h says whose)
    bool dead{false};
};

struct FallNews
{
    enum class Kind : std::uint8_t
    {
        Fell,
        Rose,
    };
    Kind kind{Kind::Fell};
    ActorId id{0};
    RoseHow how{RoseHow::Self};
    double seconds{0.0}; // down, for Rose
};

class FallOutcomes
{
  public:
    // Each look, with the time in seconds of play. A fall of ours begun says
    // Fell; one that ends with them on their feet says Rose, once. Death, a
    // take, being out of the look, or the fall becoming another's (a mod of
    // case A, a handoff of the player's) end it with nothing said.
    [[nodiscard]] std::vector<FallNews> Step(std::span<const FallLook> looks, double now);

    // We raised them, or saw them healed or the fight won: said at the Rose of
    // this fall. Nothing for one we do not have down. The later word wins.
    void Note(ActorId id, RoseHow how) noexcept;

    // A mod takes this fall (FHU_Take): true when it is ours and not taken
    // yet. Nothing more is said of it. `oursNow`: the caller sees them down by
    // a fall of ours this moment, before a look has told of it -- a mod that
    // takes as they fall: taken, with no Fell.
    bool Take(ActorId id, bool oursNow, double now);
    // Taken and not yet seen up or dead: nobody of ours goes to them. Out of
    // the look meanwhile (left the high process, a cell change) is still
    // taken: back in it, still lying, they are not ours again.
    [[nodiscard]] bool Taken(ActorId id) const noexcept;
    // The engine says they went into bleedout again: a taken fall of theirs
    // is over, though no look saw them up (they stood and fell between two
    // looks, or the tick slept). True when one was. The new fall is a look's
    // to find, ours as any other.
    bool FellAgain(ActorId id) noexcept;
    // Down by a fall of ours, not taken.
    [[nodiscard]] bool Ours(ActorId id) const noexcept;
    [[nodiscard]] bool Empty() const noexcept
    {
        return falls_.empty();
    }
    // A fall of ours not taken is lying: its end is to be told.
    [[nodiscard]] bool Pending() const noexcept;

    // Ended with nothing said and nothing more to say: the player's fall lost
    // (FHU_Defeat is its end).
    void End(ActorId id) noexcept;

    // A load, or a new game.
    void Forget() noexcept;

  private:
    struct Fall
    {
        ActorId id{0};
        double since{0.0};
        RoseHow how{RoseHow::Self};
        bool taken{false};
    };
    std::vector<Fall> falls_;
};

} // namespace fhu
