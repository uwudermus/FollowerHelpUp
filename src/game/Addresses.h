// Our own code, first written in our fork of Follower Tactics (branch helpup-prompt).
#pragma once

#include <cstddef>
// Every address taken from the game rather than from CommonLibSSE-NG, each an
// (SE, AE) pair of Address Library ids. The AE halves read on 1.6.1170 and
// the same on 1.7.104, instruction for instruction (2026-12-22), the SE
// halves on 1.5.97 (2026-12-21, found by the shape of the AE body and settled
// by who calls them).

namespace fhu::game::addr
{

// The add-an-area: appends to the controller's list of combat areas and takes
// one reference, with no lock. What the engine calls after building a Hold
// Position area (33259 on AE, 32510 on SE) and the controller's default one
// (33214, 32467); CombatArea.cpp adds ours through it. NOT THE SAME CALL on
// both: AE's takes the controller and finds the list in it, SE's takes the
// list itself (its callers pass the controller + 0x78).
inline constexpr REL::RelocationID kAddCombatArea{32526, 33280};

// CombatAreaReference's constructor: (this, the controller, the reference
// the area follows, the radius), returning this. It counts the object into
// NiRefObject's total, takes the centre and the space from the reference
// and its handle, and leaves the area valid, enabled, at priority 1 with a
// quarter-second update. The same on both, instruction for instruction.
inline constexpr REL::RelocationID kCombatAreaReferenceCtor{43261, 44462};

// Actor::Update(float delta) in PlayerCharacter's first vtable: the
// player's own update, once a frame on the game thread while the game
// runs. Slot 0xAD on SE and AE by CommonLib's layout (Actor.h; VR's is
// another and is not used). The game's pulse is taken here and the help up
// ring puts its point on the screen from here (PlayerPulse.cpp); seen
// working in play on 1.6.1170 in the fork (2026-12-07), not read from the
// executable by us.
inline constexpr std::size_t kPlayerUpdateSlot = 0xAD;

// TESPackage::CreatePackage(type): a new package with the data object its
// type needs. The ids are CommonLibSSE-NG's (TESPackage.h); its declaration
// takes PACKAGE_PROCEDURE_TYPE, whose kPackage is 46, where the engine takes
// the record's PKDT type, kPackage 18 (Follower Tactics' notes: given 46 the
// package comes back with no data). RunOrder.cpp calls it with 18.
inline constexpr REL::RelocationID kCreatePackage{28732, 29496};

// game/RunMode.cpp. Called where ReadHere() says so.
// (controller): ignoringCombat on and the combat behaviour stopped; and off
// again, the behaviour started from its root. What the engine calls (39181 on
// AE, 38221 on SE)
// as a package with Ignore Combat becomes current, and as it goes.
inline constexpr REL::RelocationID kMuteCombatAI{529274, 33247};
inline constexpr REL::RelocationID kUnmuteCombatAI{529275, 33248};
// (actor): the style they fight by -- the reference's ExtraCombatStyle, else
// the running package's, else the record's.
inline constexpr REL::RelocationID kGetCombatStyle{37586, 38536};
// (extra data list, style): sets its ExtraCombatStyle; null takes it off.
inline constexpr REL::RelocationID kSetExtraCombatStyle{11879, 12018};

// PlayerCamera::CheckCameraCollision(camera, point, bool): whether something
// stands between the player and that point, the point brought in if so. What
// the bleedout camera asks of its own place (50716 on AE; 49788 on SE, there
// through 49791). game/DownCamera.cpp.
inline constexpr REL::RelocationID kCheckCameraCollision{49899, 50832};

} // namespace fhu::game::addr
