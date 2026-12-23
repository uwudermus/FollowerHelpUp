#pragma once
// The key (or gamepad button) the player helps up with, once the ring over a
// fallen follower is full. Read from the game's own input, and kept from the
// game while the ring asks for it, so that the same press does not also parry
// or open a conversation; at any other moment nobody's input is touched.

#include <string_view>

namespace fhu::game
{

// Once, after the game's data is loaded.
void InstallHelpKey();

// The key and the button to listen for (core/Keys.h), 0 for none. Any thread.
void SetHelpKeys(int key, int button);

// What to show for it: the button's name after a gamepad was used last, the
// key's otherwise; empty when there is none to press.
[[nodiscard]] std::string_view HelpKeyLabel();

// Whether a press counts now. Told each frame from the player's update while
// a full ring waits for the player.
void WantHelpKey(bool wanted);

// Held down now, while it counts.
[[nodiscard]] bool HelpKeyHeld();

// Pressed since it was last asked, while it counted. Asking forgets it.
[[nodiscard]] bool TakeHelpKeyPress();

} // namespace fhu::game
