// Our own code, first written in our fork of Follower Tactics (branch helpup-prompt).
#pragma once

#include <string>
// Drawing a follower somewhere in a fight without taking them out of it.
//
// A combat controller keeps a list of combat areas; the one it is in decides
// what it may chase, and an actor outside its area is walked back into it
// by the combat AI itself -- what keeps a guard at a post, and what a Hold
// Position package does (an area at priority 3; the controller's default
// is at 1). An area of the engine's own kind (CombatAreaReference) can be
// centred on a reference and follow it, re-centred every quarter second.
// Put on a follower's controller around someone, it walks the follower to
// them while they go on fighting -- blocking, swinging at what is in the
// way -- which no package can do (a package that moves them is a package
// that takes them out of the fight).
//
// The idea, and the layout below, were first worked out by Fight With Me
// (fatalCMD, github.com/fatalCMD/fight-with-me), which keeps companions in
// a healer's circle this way. This is our own implementation of the same
// engine mechanism; no code of theirs is used.
//
// The area is built by the engine's own constructor and added by the
// controller's own add-an-area, both read on AE alone (game/Addresses.h):
// on SE and VR nothing is made. The layout, which finding and re-aiming
// ours needs, is confirmed against the controller's own default area
// before the first one is made, and nothing is made if it does not match:
// CombatAreasAvailable() says so, and a follower then helps only someone
// they already stand by.
//
// What the save sees (read from 1.6.1170, 2026-12-11): an area has a save
// and a load of its own (vtable 210129, slots 3 and 4: 44465, 44466), and
// its save writes the owner at +18 as a form -- it reads a form id at
// owner + 0x14. Our owner mark is the address of a byte of this DLL, so
// before every save each area of ours is disabled and its owner set to
// null (OrphanAllAreas): what a save may hold is an engine's own area,
// switched off, with no mark of ours, which goes with its controller when
// the fight ends.

namespace RE
{
class Actor;
class TESObjectREFR;
} // namespace RE

namespace fhu::game
{

// Whether areas can be made at all on this runtime: AE or 1.5.97, and the
// vtables found.
[[nodiscard]] bool CombatAreasAvailable();

// Draw `actor` to within `radius` of `centre`: our area on their combat
// controller, made the first time and re-centred and re-enabled after that.
// False when nothing could be put there: no combat controller (they are
// not fighting), the layout not confirmed yet or not matching.
bool DrawInCombat(RE::Actor *actor, RE::TESObjectREFR *centre, float radius);

// Let them go: our area on their controller, if any, disabled. The
// controller owns it and frees it with itself.
void ReleaseDraw(RE::Actor *actor);

// Before a save, and before a load: every area of ours, on whoever it was
// made, disabled and its owner mark taken off, and the list of who carries
// one forgotten. An area orphaned so is remembered with its controller
// until a load: the next draw on that controller marks it ours again
// instead of making one more.
void OrphanAllAreas();

// The game is being left -- a load, a new game: who carries an area is
// forgotten without a look at any actor, since they are on their way out
// and their controllers take the areas with them.
void ForgetAreas();

} // namespace fhu::game
