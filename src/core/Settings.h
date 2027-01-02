#pragma once
// Every number of the mod a player may set outside the game: one struct, its
// defaults here, and the text of FollowerHelpUp.ini turned into it. The game
// side reads the file and logs the notes (game/Settings.cpp); what the text
// means is decided here, where a wrong number can be tested. No Skyrim.
//
//   [HelpUp]
//   DefaultRunDistance = 1536
//   [Balance]
//   HoldSeconds = 3
//
// A value that cannot be read, or that makes no sense, leaves the default
// standing and adds a note. The parser never fails: a broken file is the
// defaults and a list of what was wrong with it.

#include "core/Keys.h"

#include <string>
#include <string_view>
#include <vector>

namespace fhu
{

// How far a follower may be asked to run to someone down, in game units
// (1536 is about 22 m). Zero: this follower never helps.
inline constexpr float kRunDistanceMin = 0.0f;
inline constexpr float kRunDistanceMax = 3072.0f;
inline constexpr float kRunDistanceDefault = 1536.0f;

struct Settings
{
    // [General]
    bool enabled{true};
    std::string logLevel{"info"}; // debug, info, warn, error

    // [HelpUp]
    // The run distance of every follower the player has not given one of
    // their own in the menu (core/Distances.h).
    float defaultRunDistance{kRunDistanceDefault};

    // [Balance] -- the numbers of a raise, as a player writes them: seconds
    // and whole percents. A number outside its range is brought to the
    // nearest end of it, with a note. core/HelpUp.h (StyleOf) turns them
    // into what the rule runs on.
    double holdSeconds{3.0};          // 0.5 to 10: time by the fallen, in all
    float raiseHealthPercent{30.0f};  // 5 to 90: health the one raised stands with
    float staminaCostPercent{30.0f};  // 0 to 100: of the helper's maximum stamina
    float coverPercent{50.0f};        // 0 to 100: of the damage taken while holding, given back
    float retreatHealthPercent{25.0f}; // 0 to 90: under it the helper lets go
    double restSeconds{5.0};          // 0 to 30: after an attempt given up
    // 0 to 10: how often each of the party is helped up in one fight; 0 is no
    // limit. Until 0.6.0 a yes or no, OncePerFight (Settings.cpp reads it still).
    int raisesPerFight{3};
    // A fallen follower nobody has helped up stays down until the fight is
    // over; off, the engine stands them up as their health comes back.
    bool stayDown{true};
    // 5 to 60: how long the player down by the own fall waits for a helper
    // before they die after all (core/OwnFall.h).
    double fallWaitSeconds{20.0};
    // With Animation Injector: a raise plays its animation (game/HelpUpPair.h).
    // Off: the fallen is raised as the ring fills, as without it.
    bool animations{true};
    // What the player presses to help up once the ring is full, by name in
    // the file (core/Keys.h); 0 is none. Not balance, but kept with it: the
    // menu writes this one section alone.
    int helpKey{KeyNamed("X")};
    int helpButton{ButtonNamed("A")};

    // Ultimo Aliento (core/Falls.h): the two stages of a follower's fall.
    bool downStages{true};
    double goldSeconds{30.0};     // 5 to 180: kneeling with nobody by them, then red
    double redSeconds{40.0};      // 10 to 300: unconscious with nobody by them, then dead
    double redHoldSeconds{20.0};  // 0.5 to 30: time by one unconscious
    float woundHealth{25.0f};     // 0 to 200: maximum health each fall takes
    bool woundIsPercent{false};   // the same in percent instead of points
    double woundHours{12.0};      // 1 to 168: hours of the game's time it lasts
    float woundCapPercent{50.0f}; // 0 to 90: all of them together take no more
    float faintPercent1{25.0f};   // 0 to 100: red at once with one wound,
    float faintPercent2{45.0f};   // with two,
    float faintPercent3{65.0f};   // with three or more
    bool followersDie{true};      // false: a red one lies there until the fight is over
    double goldHoldSeconds{20.0};
    bool standAfterFight{false};    // true: a kneeling one stands by themself once the fight is over   // 0.5 to 30: time by one kneeling to stand them
    float downHealthPercent{30.0f}; // 1 to 100: health one kneels with; struck to nothing, red
    bool playerFall{true};          // the player falls too (in place of Player Self Revive)
    bool selfRevive{true};          // kneeling (gold), the player may stand themself
    double selfReviveSeconds{10.0}; // 0.5 to 60: holding the key that long
    float selfReviveHealthPercent{30.0f}; // 5 to 100: health they stand with
    bool crawlAway{true};            // gold: on the knees toward the player, away from foes; stops when helped
    bool holdToHelp{false};         // the player helps by holding the key the whole time, as in Left 4 Dead
    int dockCorner{1};              // 0 top left, 1 top right, 2 bottom left, 3 bottom right
    float dockXPercent{3.0f};       // 0 to 40: from the side of the screen
    float dockYPercent{12.0f};      // 0 to 60: from the top or the bottom
    float dockSizePercent{70.0f};   // 40 to 150: the rings in the corner
    float ringSizePercent{100.0f}; // 50 to 250: the ring over the fallen
    bool ragdoll{true};           // false: a red one kneels as a gold one does

    friend bool operator==(const Settings &, const Settings &) = default;
};

// The settings a file's text describes. `notes` gains one line for each thing
// that was not understood or not accepted; an empty text is the defaults and
// no notes.
[[nodiscard]] Settings ParseSettings(std::string_view iniText, std::vector<std::string> &notes);

// The same, read over `settings` instead of the defaults: what the text says
// replaces what was there, the rest stays. A value it gets wrong leaves the
// one before standing, with a note.
[[nodiscard]] Settings ParseSettingsOver(Settings settings, std::string_view iniText,
                                         std::vector<std::string> &notes);

// The menu's balance file read over `settings`: only its [Balance] values
// are taken. Anything else in it (a section copied in by hand) is read for
// its notes and left out, so the file cannot switch the mod off or change a
// probe (game/Settings.cpp).
[[nodiscard]] Settings ParseBalanceOver(Settings settings, std::string_view iniText,
                                        std::vector<std::string> &notes);

// The file's text with every [Balance] value set to `settings`' -- what the
// menu's Settings page saves. Nothing else moves: comments, the other
// sections, the order, the line ends and a byte-order mark stay as they are.
// A key the text lacks is added at the end of [Balance]; a text without the
// section gains it at its end. A line of a key an older version wrote goes:
// what it said is in `settings` by now, under the key of today.
[[nodiscard]] std::string WithBalance(std::string_view iniText, const Settings &settings);

// `from`'s [Balance] put into `to`; the rest of `to` stays.
void CopyBalance(Settings &to, const Settings &from) noexcept;
// Of those, the two stages of a fall alone (core/Falls.h).
void CopyStages(Settings &to, const Settings &from) noexcept;

} // namespace fhu
