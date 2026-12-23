// Our own code, first written in our fork of Follower Tactics (branch helpup-prompt).
#pragma once
// Followers raising each other from bleedout (core/HelpUp.h has the rules
// and why). Each tick the fallen of the party are matched with the followers
// able to help (core/Choose.h): the one chosen is drawn over to the fallen
// through the fight by a combat area of the engine's own kind
// (game/CombatArea.h), held by them with the same area made small, and after
// three seconds there in all -- a knock stops the count, it does not undo it --
// the fallen stands with 30% of their health; the helper pays in stamina.
// The ring full, the raise plays its animation where one can be played
// (game/HelpUpPair.h); the player starts theirs with a key.
// While they hold there, half of the health they lose is given back to them. A ring over the fallen fills for that moment
// (game/HelpUpRing.h). The player is neither raised nor a helper.

#include <cstdint>
#include <vector>

namespace RE
{
class Actor;
} // namespace RE

namespace fhu::game
{

// Each tick, fighting or not: attempts under way are stepped (one must not
// outlive its fight), then whoever is down and unattended is matched with a
// helper from `followers`, and those attempts begin. Game thread, with the
// state lock held. False when there is nothing left to see to -- nobody
// down, no attempt, no rest, nobody raised whose fight is still on -- and
// the tick may sleep until the next follower goes down.
[[nodiscard]] bool TickHelpUps(double now, const std::vector<RE::Actor *> &followers);

// Let every attempt go: before the game is left for another save. The areas
// are released first. (Not before a save: an attempt carries on through
// one, plugin.cpp.)
void EndAllHelpUps(const char *why);

// Let every attempt for one target go at once, as EndAllHelpUps does for all:
// attempts and their pairs, rings. For the player also: every run order is a
// run to them, so the helpers on their way are let go and sent back to the
// fight, and a heal waiting to be taken is forgotten. The state lock is the
// caller's, as for EndAllHelpUps; none is taken here.
void EndHelpUpsFor(std::uint32_t targetId, const char *why);

// Each frame, from the player's update: while the player is down, who is in
// their fight is noted from the frame they fall, not from the next look.
// Game thread, as the looks are (they come by the game's task queue), so the
// lists need no lock.
void NoteFallFrame();

// Each frame, from the player's update: the help-up animation
// (game/HelpUpPair.h) and the wait of a full ring for the player's key. Takes
// the state lock when there is either.
void TickHelpUpFrame(float seconds);

// Before a save: the fallen followers kept down (for a helper, or until the
// fight is over) are let go, so that no save holds the flag; the next look
// keeps them again, or the next frame, where a mod that speaks the API has them.
void LetFallenStandBeforeSave();

// A mod's word over the API ends our keeping of a follower at once: FHU_Take
// (`taken`), FHU_Up, FHU_Lost. The no-recovery flag is one bit: what the mod
// sets after its word is its own, and stays. Any thread, no lock held.
void LetKeptGo(std::uint32_t targetId, bool taken);

// Forget everything: a game loaded or begun. The handles mean nothing in it.
void ResetHelpUps();

// The menu changed the balance (game/Settings.h, SaveBalance): taken at
// once, or once the help up under way ends. With the state lock held.
void ApplyBalance();

} // namespace fhu::game
