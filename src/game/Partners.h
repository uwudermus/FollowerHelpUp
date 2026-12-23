#pragma once
// The API for other mods' authors, case A: their fall, our help. A mod puts
// the player or a follower down and stands them up by itself; it tells us
// "down", "up" and "lost", and hears of the help and of the raise, all by
// SKSE mod events with the fallen as the sender (MODDING.md has the contract,
// core/Partners.h what is kept of it).
//
// Words come on whatever thread they are said on, a script's among them, and
// inside our own when a DLL answers at once. So there is a small lock of its
// own here, never held while an event goes out, and an event goes out only
// with the state lock let go (FlushPartnerEvents): SKSE's dispatcher holds a
// lock over its listeners.

#include "core/Partners.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace RE
{
class Actor;
} // namespace RE

namespace fhu::game
{

// The partner files, and the listener. Once, when the game's data is loaded,
// before the own fall is installed: it stays off with a partner there.
void InstallPartners();

// The mods that say by a file of theirs that they speak the API
// (Data\SKSE\Plugins\FollowerHelpUp\Partners\<name>.txt). Any thread, after
// InstallPartners.
[[nodiscard]] const std::vector<std::string> &PartnerMods() noexcept;
[[nodiscard]] bool AnyPartnerMod() noexcept;

// One of them said that this actor is down. Any thread.
[[nodiscard]] bool PartnerHolds(RE::Actor *actor);
[[nodiscard]] bool AnyPartnerFall();
// It was asked to stand them up and has not answered yet.
[[nodiscard]] bool PartnerAsked(std::uint32_t id);
// It said "up" and not "down" again since.
[[nodiscard]] bool PartnerSaidUp(std::uint32_t id);
// It let go of them, and they are in the engine's bleedout still. Told how
// they are now, and forgets it the first time they are not.
[[nodiscard]] bool PartnerOver(std::uint32_t id, bool bleedingOut);
// Not taken: a fall our own has begun ends by its rules.
void RefusePartner(std::uint32_t id);
// Its name, for the log; empty when none has them.
[[nodiscard]] std::string PartnerOf(std::uint32_t id);

// Case B (game/Outcomes.h): the mods that take the player's lost fall, by a
// file of theirs (Data\SKSE\Plugins\FollowerHelpUp\Takers\<name>.txt).
[[nodiscard]] const std::vector<std::string> &TakerMods() noexcept;
// Told to every mod that listens; the fallen is the sender. Go out at the
// next flush. Any thread.
void SayFell(std::uint32_t id);
void SayRose(std::uint32_t id, std::string_view how, float seconds);
void SayDefeat(std::uint32_t id, float seconds);

// Please raise. False when none has them down. Goes out at the next flush.
bool AskPartner(RE::Actor *actor, float healthShare);

// Each look: the silent ones and the dead forgotten, and what became of the
// help told to the rest. `now` in seconds of play. Returned: those whose raise
// was asked for and came to nothing.
[[nodiscard]] std::vector<std::uint32_t> StepPartners(double now, const std::function<bool(std::uint32_t)> &helped);
void TellPartners(const std::function<HelpState(std::uint32_t)> &stateOf);

// What was said above goes out. Game thread, no lock held.
void FlushPartnerEvents();

// Before a load, and as the game is left. Not after a load: a DLL may say
// "down" again before we hear that it is done.
void ForgetPartners();

} // namespace fhu::game
