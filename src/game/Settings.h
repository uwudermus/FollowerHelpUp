#pragma once
// FollowerHelpUp.ini, read from the game's folder. What the text means is
// core's (core/Settings.h).

#include "core/Settings.h"

namespace fhu::game
{

// The settings the mod is running on. Read and replaced with the state lock
// held (game/State.h), the one load at plugin start aside.
[[nodiscard]] const Settings &CurrentSettings();

// Reads Data/SKSE/Plugins/FollowerHelpUp.ini, says in the log what it could
// not use, and sets the log's level. An absent file is the defaults. Called
// when the plugin loads and again whenever a save is loaded, so a number can
// be changed without restarting the game.
void LoadSettings();

// The menu's Settings page: `balance`'s [Balance] becomes what the mod runs
// on and is written into FollowerHelpUp_Balance.ini (read over the ini at
// every load), the rest of that file untouched. False when
// the file could not be written (the numbers hold until the next load all
// the same). With the state lock held.
bool SaveBalance(const Settings &balance);

} // namespace fhu::game
