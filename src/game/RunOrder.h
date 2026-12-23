#pragma once
// An order to run to the fallen player that the combat AI cannot overrule.
// First a probe of the test builds ([Probe] RunOrder, 2026-12-15); its mode 3
// is fixed behaviour since 0.3.5, with no setting: on every run to the fallen
// player the helper is ordered there from the first moment, taken out of the
// fight (again whenever the engine draws them back in), covered on the way,
// and let go the step they arrive. Seen in play on 2026-12-15: in a fight
// with ten soldiers both followers stood 500 to 1100 units from the fallen
// player for a whole minute, fighting their own targets; the combat area we
// draw them with does not take a helper out of a crowd, and the player died.
//
// The order is a package made in memory: a copy of Skyrim.esm's
// DefaultFollowPlayerRun (0004B040, Follow template, the player as target)
// with IgnoreCombat, its follow radii brought inside the reach, and one
// condition, GetIsReference(<the helper>), so that it passes for them alone
// and for nobody once its parameter is cleared. It goes to the front of the
// alias package array that holds the helper's running package, where the
// engine looks first, and comes out of every array of theirs when it ends.
// Nothing of it is in a save: every order is taken back before the game
// writes one. No plugin file.
//
// What is relied on, read in Follower Tactics' notes (dev/MAGIC.md, "Forms
// at runtime" and "Where a record goes"; their code is not used here):
// TESPackage::CreatePackage with the record type 18; the engine's
// TESCustomPackageData::Copy copies inputs, template and name map; a float
// input keeps its value 0x10 into its data object; a package placed through
// Actor::PutCreatedPackage is not evaluated in a fight, the alias arrays are.

// Since 2026-12-20, on 1.6.1170: given at once and alone to those whose
// combat style another mod holds (game/RunMode.h), and with it they stay in
// combat, their combat AI muted, instead of being taken out of it.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace RE
{
class Actor;
}

namespace fhu::game
{

// Order `helper` to run to the player. True when the order stands (made now
// or already standing). Game thread. To one who runs by the runner
// style only with `noArea`, when they have no other way over (game/RunMode.h);
// one at a time only where it takes them out of combat (not 1.6.1170).
bool OrderRunToPlayer(RE::Actor *helper, bool noArea = false);

// Whether orders are given at all here: on the game version they were read
// on, not with Shadow of Skyrim, and not once the order's package could not
// be made this session. Game thread.
[[nodiscard]] bool RunOrdersAvailable();

// Why the order cannot be made from Skyrim.esm's DefaultFollowPlayerRun
// (another mod changed it), or that making it failed this session, for the
// Status page; empty when it can, or when the forms are not loaded
// yet. From the menu's thread too.
[[nodiscard]] std::string RunOrderSourceTrouble();

// Whether `helper` is under an order now. Game thread.
[[nodiscard]] bool UnderRunOrder(const RE::Actor *helper);

// In the fight, as the mod reads it: in combat, or under an order. The
// order's IgnoreCombat may take them out of combat as the engine counts it,
// and none of the mod's "in the fight" reads may then end the run, pass the
// helper over. Not for "is the fight over": an order would keep a won fight
// going (HelpUp.cpp asks game/Party.h FoesFightParty for that).
[[nodiscard]] bool InFight(RE::Actor *actor);

// Take the order off the helper with this form id, saying why. Nothing when
// there is none. Game thread.
void EndRunOrder(std::uint32_t helperId, const char *why);

// The order did not bring them to the player: taken off, and none is given
// to this helper again until the player is up (as for one who never took
// it). Nothing when there is none. Game thread.
void RefuseRunOrderThisFall(std::uint32_t helperId, const char *why);

// Whether an order may be given to the helper with this form id at all now:
// not one it could not be made for, nor one refused for this fall. Game thread.
[[nodiscard]] bool RunOrderOpenTo(std::uint32_t helperId);

// Whether `helper` is covered on the way (a share of the damage given back,
// as by the fallen): every follower, whichever way they run. Game thread.
[[nodiscard]] bool CoversOnTheWay(const RE::Actor *helper);

// Every helper under an order who is in combat is taken out of it again,
// and counted for the line that lets them go. Every frame, from the
// player's update, and each look. Game thread.
void KeepOrderedOutOfCombat();

// Before a save and before a load: every order taken back. Game thread.
void EndAllRunOrders(const char *why);

// Each look: an order the helper has never been seen running for 3 s
// (knocked down not counted) is let go, and that helper is given no order
// again until the player is up -- the combat area draws them over, as in
// 0.3.0. Under an order not taken they would be kept out of combat for
// nothing. Game thread.
// Says whose orders it took off, to be told to fight again.
std::vector<std::uint32_t> LookAtRunOrders(double now, bool playerDown);

// A load or a new game: the helpers refused an order are asked again.
void ForgetRunOrderRefusals();

// The ids of the helpers under an order now, for the tick's sweep.
[[nodiscard]] std::size_t RunOrderCount();
[[nodiscard]] std::uint32_t RunOrderHelperAt(std::size_t index);

} // namespace fhu::game
