#pragma once
// Falls that other mods tell of by themselves, over the API (MODDING.md):
// who is down, by which mod, and what has been said to it. "Down", "up" and
// "lost" come by SKSE mod events (game/Partners.h); what they mean is here,
// where it is tested. No Skyrim, no lock.

#include "core/Ids.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fhu
{

// Mod names without regard to case: the game's string pool keeps one
// spelling of a word and may hand back another's.
[[nodiscard]] bool SameName(std::string_view a, std::string_view b) noexcept;

// What the mod is told of the help (FHU_Help): the numbers are the API's.
enum class HelpState
{
    Nobody = 0,
    OnTheWay = 1,
    By = 2, // and the ring fills
};

// "Down" without its seconds holds for this long.
inline constexpr double kPartnerWord = 10.0;
// Asked to stand them up and silent for this long: nothing will come of it.
inline constexpr double kPartnerSilence = 10.0;

struct PartnerFall
{
    ActorId id{0};
    std::string mod;
    double left{kPartnerWord}; // until its silence counts as up
    bool asked{false};         // to stand them up
    double askedFor{0.0};
    HelpState told{HelpState::Nobody};
};

class PartnerFalls
{
  public:
    enum class Heard
    {
        New,
        Again,     // its seconds begin anew, nothing else changes
        TakenOver, // another mod had them: they are this one's now
    };
    Heard Down(ActorId id, std::string_view mod, float seconds);
    // True when `mod` had them down; another's word changes nothing.
    bool Up(ActorId id, std::string_view mod);
    bool Lost(ActorId id, std::string_view mod);

    void Asked(ActorId id) noexcept;
    // Whether it is news to the mod: told once for each change.
    bool Tell(ActorId id, HelpState state) noexcept;

    [[nodiscard]] const PartnerFall *Of(ActorId id) const noexcept;
    // The last of them ended by "up", and no new fall since.
    [[nodiscard]] bool SaidUp(ActorId id) const noexcept;
    // Ended by a word or by silence, and they have not been seen on their feet
    // since (SeenUp).
    [[nodiscard]] bool Over(ActorId id) const noexcept;
    void SeenUp(ActorId id) noexcept;
    [[nodiscard]] std::vector<ActorId> Ids() const;
    [[nodiscard]] bool Empty() const noexcept
    {
        return falls_.empty();
    }

    // Seconds of play gone by. The mod's own seconds stand still while a
    // helper is by them or on the way: it may have stopped its clock. Those it has gone
    // silent on are forgotten, and returned.
    [[nodiscard]] std::vector<PartnerFall> Step(double seconds, const std::function<bool(ActorId)> &helped);

    void Forget(ActorId id); // as if it had never been said
    void Clear() noexcept;

  private:
    [[nodiscard]] PartnerFall *Find(ActorId id) noexcept;
    bool End(ActorId id, std::string_view mod);

    std::vector<PartnerFall> falls_;
    std::vector<ActorId> saidUp_;
    std::vector<ActorId> over_;
};

// The mods that answered a raise too late for its animation the last time
// (core/FallenHold.h, PaceOf): raised without one, and the helper not put on
// the mark, until one of them answers in time again. Kept until the game is
// closed.
class SlowMods
{
  public:
    void Note(std::string_view mod, bool slow);
    [[nodiscard]] bool Slow(std::string_view mod) const noexcept;

  private:
    std::vector<std::string> slow_;
};

} // namespace fhu
