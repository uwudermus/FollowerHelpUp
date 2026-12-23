#pragma once
// The player's own fall (core/OwnFall.h), for a game with no
// death-alternative mod: the player is kept essential, so a killing blow
// puts them into the engine's bleedout as it does a follower, and followers
// help them up the same way. If nobody comes in time, the player dies after
// all.
//
// The essential flag goes on the player's record as the game holds it in
// memory (the actor's own flag alone the engine works out afresh every
// frame: seen in own-fall-1). It is taken off before every save and every
// load and put back on the next frame, so that no save should carry it: the
// mod can be removed and the player dies as usual. That the save never
// carries it is checked in the log after each load, not yet proven.

#include "core/OwnFall.h"

#include <string>
#include <string_view>
#include <vector>

namespace fhu::game
{

// Once, when the game's data is loaded: which death-alternative mods are in
// the load order, supported or not, and the brawl quest.
void InstallOwnFall();

// A death-alternative mod is in the load order, supported by this mod or not
// (the own fall then stays off: another mod decides what a fall is).
[[nodiscard]] bool AnyDeathModPresent() noexcept;

// Revenge and Respawn's two globals were found: it takes a lost fall.
[[nodiscard]] bool RevengeRespawnPaired() noexcept;
// Revenge and Respawn without them: a version before 1.4 (the own fall is off).
[[nodiscard]] bool RevengeRespawnTooOld() noexcept;
// The death-alternative mods found that this mod does not support, by name
// (not Revenge and Respawn, not the API's partners). Any thread.
[[nodiscard]] std::vector<std::string> UnsupportedDeathMods();

// The player's fall is lost: being let die, or handed over. Any thread.
[[nodiscard]] bool PlayerFallLost() noexcept;

// The player lies down by the own fall: held there, or lost and handed over
// and still lying (game/DownCamera.h turns the camera then). Any thread.
[[nodiscard]] bool OwnFallLying() noexcept;

// A mod said FHU_Take of the player (the API's case B). Taken only while a
// taker is waited for after FHU_Defeat, and once; the wait reads it on the
// next frame. Any thread.
[[nodiscard]] bool HearDefeatTaken(std::string_view mod);

// Whether the own fall is on now: the menu's switch, no death-alternative
// mod, no brawl. Game thread.
[[nodiscard]] bool OwnFallActive();

// The player lies in the engine's bleedout by the own fall. Game thread.
[[nodiscard]] bool PlayerDownByOwnFall();

// Once a frame, from the player's update (game/PlayerPulse.h): the flag put
// on, or taken off, as the own fall is on or off. Game thread.
void KeepOwnFallFlag();

// What a look sees around the player, for the wait.
struct OwnFallLook
{
    bool helped{false};           // a helper has reached the player and is at it: the wait's clock stops
    bool onTheWay{false};         // a helper is by them or on the way, for the log
    bool partyFighting{false};    // the player or a follower is in combat
    bool followerStanding{false}; // a follower nearby is on their feet
    bool partyDown{false};        // a follower in bleedout, and none in the fight on their feet
    bool fighterStanding{false};  // a follower nearby on their feet who fought at some look of this fall
    int foesLeft{0};              // of the foes seen fighting the party this fall, how many are alive and about
    bool nobodyToCome{false};     // no follower on their feet near or in the fight, and nobody on the way
    float threshold{0.0f};        // the health at which the engine stands them up, for the log
    double waitSeconds{20.0};     // how long they wait for a helper: the balance's
};

// Each look while anyone is down: the wait for a helper, and the end of it.
// A death is done here; a stand-up is returned, for the caller to raise the
// player as a helper would (with no helper to pay for it). Game thread.
[[nodiscard]] OwnFallEnd StepOwnFall(double now, const OwnFallLook &look);

// Just before a raise of the player down by the own fall (a helper, or the
// fight won): the hold off, so that the health given stands them up at once,
// and the engine's own full heal on standing taken back to `standWith`.
// Nothing when the player is not down by the own fall.
void ReleaseOwnFallHold(float standWith);

// Before a save: the flag off, so the save never carries it.
void OwnFallBeforeSave();

// Before a load or a new game: the flag off and the wait forgotten.
void OwnFallBeforeLoad();

// The menu's switch was clicked (saved in core/Distances.h by the menu).
// Switched off while the player lies there by it: they die, on the next frame.
void SetOwnFallSwitch(bool on);
// A load began and did not finish: the own fall is off until a game is
// loaded, whatever the save's choice (review of rc1). The menu says so.
[[nodiscard]] bool OwnFallLoadUnfinished();

// After a load or a new game, with the save's records read and the state
// locked: the switch as saved, and what the save brought, for the log.
void OwnFallAfterLoad();

} // namespace fhu::game
