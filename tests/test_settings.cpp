// FollowerHelpUp.ini: the text of the file into the numbers the mod runs on.

#include "core/Settings.h"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

using fhu::ButtonName;
using fhu::ButtonNamed;
using fhu::KeyName;
using fhu::KeyNamed;
using fhu::ParseSettings;
using fhu::Settings;

namespace
{

[[nodiscard]] bool AnyNoteNames(const std::vector<std::string> &notes, std::string_view word)
{
    return std::ranges::any_of(notes, [&](const std::string &note) { return note.find(word) != std::string::npos; });
}

} // namespace

TEST_CASE("settings: an empty file gives the defaults")
{
    std::vector<std::string> notes;
    const Settings settings = ParseSettings("", notes);

    REQUIRE(notes.empty());
    REQUIRE(settings.enabled);
    REQUIRE(settings.logLevel == "info");
    REQUIRE(settings.defaultRunDistance == 1536.0f);
}

TEST_CASE("settings: values are read by section and key")
{
    std::vector<std::string> notes;
    const Settings settings = ParseSettings("[General]\n"
                                            "Enabled = false\n"
                                            "LogLevel = debug\n"
                                            "[HelpUp]\n"
                                            "DefaultRunDistance = 600 ; a short leash\n",
                                            notes);

    REQUIRE(notes.empty());
    REQUIRE_FALSE(settings.enabled);
    REQUIRE(settings.logLevel == "debug");
    REQUIRE(settings.defaultRunDistance == 600.0f);
}

TEST_CASE("settings: a run distance of zero is allowed -- nobody helps unless the menu says so")
{
    std::vector<std::string> notes;
    const Settings settings = ParseSettings("[HelpUp]\nDefaultRunDistance = 0\n", notes);

    REQUIRE(notes.empty());
    REQUIRE(settings.defaultRunDistance == 0.0f);
}

TEST_CASE("settings: a run distance that makes no sense leaves the default and says so")
{
    for (const char *bad : {"-5", "4000", "abc", ""})
    {
        std::vector<std::string> notes;
        const Settings settings =
            ParseSettings(std::string("[HelpUp]\nDefaultRunDistance = ") + bad + "\n", notes);

        CAPTURE(bad);
        REQUIRE(settings.defaultRunDistance == 1536.0f);
        REQUIRE(notes.size() == 1);
        REQUIRE(AnyNoteNames(notes, "DefaultRunDistance"));
    }
}

TEST_CASE("settings: an unknown key, an unknown section and a stray line are each noted, and nothing fails")
{
    std::vector<std::string> notes;
    const Settings settings = ParseSettings("Stray = 1\n"
                                            "[General]\n"
                                            "Speed = 3\n"
                                            "just words\n"
                                            "[Potions]\n"
                                            "Give = true\n"
                                            "[HelpUp]\n"
                                            "DefaultRunDistance = 800\n",
                                            notes);

    REQUIRE(settings.defaultRunDistance == 800.0f);
    REQUIRE(notes.size() == 4);
    REQUIRE(AnyNoteNames(notes, "Stray"));
    REQUIRE(AnyNoteNames(notes, "Speed"));
    REQUIRE(AnyNoteNames(notes, "just words"));
    REQUIRE(AnyNoteNames(notes, "Potions"));
}

TEST_CASE("settings: a log level nobody knows leaves info and says so")
{
    std::vector<std::string> notes;
    const Settings settings = ParseSettings("[General]\nLogLevel = loud\n", notes);

    REQUIRE(settings.logLevel == "info");
    REQUIRE(notes.size() == 1);
}

TEST_CASE("settings: a file saved with a byte-order mark and Windows line ends reads the same")
{
    std::vector<std::string> notes;
    const Settings settings = ParseSettings("\xEF\xBB\xBF[HelpUp]\r\nDefaultRunDistance = 1024\r\n", notes);

    REQUIRE(notes.empty());
    REQUIRE(settings.defaultRunDistance == 1024.0f);
}

// The file a player installs says what the code does when there is no file.
TEST_CASE("settings: the shipped ini is the defaults, with no notes")
{
    std::ifstream file(FHU_ASSETS_DIR "/FollowerHelpUp.ini", std::ios::binary);
    REQUIRE(file);
    const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    std::vector<std::string> notes;
    const Settings settings = ParseSettings(text, notes);

    REQUIRE(notes.empty());
    REQUIRE(settings == Settings{});
}

TEST_CASE("settings: the balance of a raise is read from [Balance]")
{
    std::vector<std::string> notes;
    const Settings defaults = ParseSettings("", notes);
    REQUIRE(defaults.holdSeconds == 3.0);
    REQUIRE(defaults.raiseHealthPercent == 30.0f);
    REQUIRE(defaults.staminaCostPercent == 30.0f);
    REQUIRE(defaults.coverPercent == 50.0f);
    REQUIRE(defaults.retreatHealthPercent == 25.0f);
    REQUIRE(defaults.restSeconds == 5.0);
    REQUIRE(defaults.raisesPerFight == 3);
    REQUIRE(defaults.stayDown);

    const Settings settings = ParseSettings("[Balance]\n"
                                            "HoldSeconds = 4.5\n"
                                            "RaiseHealthPercent = 50\n"
                                            "StaminaCostPercent = 0\n"
                                            "CoverPercent = 75\n"
                                            "RetreatHealthPercent = 10\n"
                                            "RestSeconds = 2\n"
                                            "RaisesPerFight = 5\n"
                                            "StayDown = false\n",
                                            notes);
    REQUIRE(notes.empty());
    REQUIRE(settings.holdSeconds == 4.5);
    REQUIRE(settings.raiseHealthPercent == 50.0f);
    REQUIRE(settings.staminaCostPercent == 0.0f);
    REQUIRE(settings.coverPercent == 75.0f);
    REQUIRE(settings.retreatHealthPercent == 10.0f);
    REQUIRE(settings.restSeconds == 2.0);
    REQUIRE(settings.raisesPerFight == 5);
    REQUIRE_FALSE(settings.stayDown);
}

TEST_CASE("settings: a balance number out of range is brought to the nearest end, with a note")
{
    std::vector<std::string> notes;
    const Settings settings = ParseSettings("[Balance]\n"
                                            "HoldSeconds = 0\n"
                                            "RaiseHealthPercent = 500\n"
                                            "CoverPercent = -20\n"
                                            "RestSeconds = abc\n",
                                            notes);
    REQUIRE(settings.holdSeconds == 0.5);
    REQUIRE(settings.raiseHealthPercent == 90.0f);
    REQUIRE(settings.coverPercent == 0.0f);
    // Not a number at all: the default stands.
    REQUIRE(settings.restSeconds == 5.0);
    REQUIRE(notes.size() == 4);
    REQUIRE(AnyNoteNames(notes, "HoldSeconds"));
    REQUIRE(AnyNoteNames(notes, "RaiseHealthPercent"));
    REQUIRE(AnyNoteNames(notes, "CoverPercent"));
    REQUIRE(AnyNoteNames(notes, "RestSeconds"));
}

namespace
{

std::string ShippedIni()
{
    std::ifstream file(FHU_ASSETS_DIR "/FollowerHelpUp.ini", std::ios::binary);
    REQUIRE(file);
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

// A balance with every number off its default.
Settings OtherBalance()
{
    Settings s;
    s.holdSeconds = 4.5;
    s.raiseHealthPercent = 50.0f;
    s.staminaCostPercent = 0.0f;
    s.coverPercent = 75.0f;
    s.retreatHealthPercent = 10.0f;
    s.restSeconds = 2.0;
    s.raisesPerFight = 7;
    s.stayDown = false;
    s.fallWaitSeconds = 35.0;
    return s;
}

} // namespace

TEST_CASE("settings: how long the fallen player waits is read from [Balance], and held to its range")
{
    std::vector<std::string> notes;
    REQUIRE(ParseSettings("", notes).fallWaitSeconds == 20.0);
    REQUIRE(ParseSettings("[Balance]\nFallWaitSeconds = 35\n", notes).fallWaitSeconds == 35.0);
    REQUIRE(notes.empty());
    REQUIRE(ParseSettings("[Balance]\nFallWaitSeconds = 1\n", notes).fallWaitSeconds == 5.0);
    REQUIRE(ParseSettings("[Balance]\nFallWaitSeconds = 500\n", notes).fallWaitSeconds == 60.0);
    REQUIRE(notes.size() == 2);
}

TEST_CASE("settings: the menu's balance written into the shipped ini reads back, and nothing else moves")
{
    const std::string shipped = ShippedIni();
    // The defaults written into the file as shipped change not a byte.
    REQUIRE(WithBalance(shipped, Settings{}) == shipped);

    const std::string written = WithBalance(shipped, OtherBalance());
    std::vector<std::string> notes;
    const Settings read = ParseSettings(written, notes);
    REQUIRE(notes.empty());
    REQUIRE(read == OtherBalance());
    // The comments stay, and so does what is not balance.
    REQUIRE(written.find("; The numbers of a raise.") != std::string::npos);
    REQUIRE(written.find("DefaultRunDistance = 1536") != std::string::npos);
    REQUIRE(written.find("HoldSeconds = 4.5") != std::string::npos);
    REQUIRE(written.find("RaisesPerFight = 7") != std::string::npos);
    REQUIRE(written.find("StayDown = false") != std::string::npos);
}

TEST_CASE("settings: only the balance is written -- the rest of the file keeps what its text says")
{
    Settings other = OtherBalance();
    other.enabled = false;
    other.defaultRunDistance = 512.0f;
    const std::string written = WithBalance("[General]\nEnabled = true\n[HelpUp]\nDefaultRunDistance = 1024\n", other);
    std::vector<std::string> notes;
    const Settings read = ParseSettings(written, notes);
    REQUIRE(read.enabled);
    REQUIRE(read.defaultRunDistance == 1024.0f);
    REQUIRE(read.holdSeconds == 4.5);
}

TEST_CASE("settings: a key the file lacks is added to [Balance]; a file without the section gains it", "[settings]")
{
    std::vector<std::string> notes;
    // An ini of 0.2.0 has no FallWaitSeconds; a section follows [Balance].
    const std::string old = "[Balance]\nHoldSeconds = 3\n\n[General]\nEnabled = true\n";
    const std::string written = WithBalance(old, OtherBalance());
    REQUIRE(ParseSettings(written, notes) == OtherBalance());
    REQUIRE(notes.empty());
    REQUIRE(written.find("FallWaitSeconds = 35") < written.find("[General]"));

    REQUIRE(ParseSettings(WithBalance("", OtherBalance()), notes) == OtherBalance());
    REQUIRE(ParseSettings(WithBalance("[General]\nLogLevel = debug", OtherBalance()), notes).logLevel == "debug");
    REQUIRE(ParseSettings(WithBalance("[General]\nLogLevel = debug", OtherBalance()), notes).restSeconds == 2.0);
    REQUIRE(notes.empty());
}

TEST_CASE("settings: writing keeps Windows line ends, a byte-order mark, a comment after a value, and any spelling")
{
    const std::string text = "\xEF\xBB\xBF[balance]\r\n  holdseconds=3   ; mine\r\nRestSeconds = 5\r\n";
    const std::string written = WithBalance(text, OtherBalance());
    REQUIRE(written.starts_with("\xEF\xBB\xBF[balance]\r\n  holdseconds= 4.5 ; mine\r\nRestSeconds = 2\r\n"));
    // Every line it added ends as the file's lines do.
    REQUIRE(written.find("\r\n") != std::string::npos);
    for (std::size_t at = written.find('\n'); at != std::string::npos; at = written.find('\n', at + 1))
        REQUIRE(written[at - 1] == '\r');
    std::vector<std::string> notes;
    REQUIRE(ParseSettings(written, notes).holdSeconds == 4.5);
    REQUIRE(notes.empty());
}

TEST_CASE("settings: copying the balance takes all of [Balance] and nothing else")
{
    Settings to;
    to.enabled = false;
    to.logLevel = "debug";
    to.defaultRunDistance = 512.0f;
    CopyBalance(to, OtherBalance());
    Settings expected = OtherBalance();
    expected.enabled = false;
    expected.logLevel = "debug";
    expected.defaultRunDistance = 512.0f;
    REQUIRE(to == expected);
}

// The test builds' [Probe] section (RunOrder, ShieldRun) is gone in 0.3.5: the
// order to run to the fallen player is fixed behaviour. An ini kept from a test
// build only gets a note; nothing in it changes what the mod does.
TEST_CASE("settings: a test build's [Probe] lines are only noted and change nothing")
{
    std::vector<std::string> notes;
    const Settings settings = ParseSettings("[Probe]\nRunOrder = 0\nShieldRun = 1\n", notes);
    REQUIRE(settings == Settings{});
    REQUIRE_FALSE(notes.empty());
    REQUIRE(AnyNoteNames(notes, "Probe"));
}

// The menu's balance lives in a file of its own, read over the shipped one:
// an update that replaces FollowerHelpUp.ini does not take it away.
TEST_CASE("settings: a second file read over the first changes only what it says")
{
    std::vector<std::string> notes;
    const Settings base =
        ParseSettings("[Balance]\nHoldSeconds = 2\nCoverPercent = 80\n[HelpUp]\nDefaultRunDistance = 512\n", notes);
    const Settings over = ParseSettingsOver(base, "[Balance]\nCoverPercent = 100\nRaisesPerFight = 0\n", notes);
    REQUIRE(notes.empty());
    REQUIRE(over.coverPercent == 100.0f);
    REQUIRE(over.raisesPerFight == 0);
    REQUIRE(over.holdSeconds == 2.0);
    REQUIRE(over.defaultRunDistance == 512.0f);
    REQUIRE(ParseSettingsOver(base, "", notes) == base);
}

TEST_CASE("settings: the balance file gives the balance alone")
{
    std::vector<std::string> notes;
    const Settings base = ParseSettings("[Balance]\nHoldSeconds = 2\n[HelpUp]\nDefaultRunDistance = 512\n", notes);
    const Settings over = ParseBalanceOver(
        base,
        "[General]\nEnabled = false\n[Balance]\nHoldSeconds = 4\nFallWaitSeconds = 45\n[HelpUp]\nDefaultRunDistance = 100\n",
        notes);
    REQUIRE(over.holdSeconds == 4.0);
    REQUIRE(over.fallWaitSeconds == 45.0);
    REQUIRE(over.enabled == base.enabled);
    REQUIRE(over.defaultRunDistance == 512.0f);
}

TEST_CASE("settings: every value the menu writes comes back from the balance file")
{
    std::vector<std::string> notes;
    Settings menu;
    menu.holdSeconds = 4.0;
    menu.raiseHealthPercent = 90.0f;
    menu.staminaCostPercent = 1.0f;
    menu.coverPercent = 100.0f;
    menu.retreatHealthPercent = 1.0f;
    menu.restSeconds = 2.0;
    menu.raisesPerFight = 10;
    menu.stayDown = false;
    menu.fallWaitSeconds = 60.0;
    menu.helpKey = KeyNamed("V");
    menu.helpButton = ButtonNamed("LB");
    menu.animations = false;
    const Settings back = ParseBalanceOver(Settings{}, WithBalance("", menu), notes);
    REQUIRE(notes.empty());
    Settings expected;
    CopyBalance(expected, menu);
    REQUIRE(back == expected);
}

TEST_CASE("settings: the limit of help ups is held to 0 to 10")
{
    std::vector<std::string> notes;
    REQUIRE(ParseSettings("[Balance]\nRaisesPerFight = 0\n", notes).raisesPerFight == 0);
    REQUIRE(notes.empty());
    REQUIRE(ParseSettings("[Balance]\nRaisesPerFight = 99\n", notes).raisesPerFight == 10);
    REQUIRE(ParseSettings("[Balance]\nRaisesPerFight = -1\n", notes).raisesPerFight == 0);
    REQUIRE(notes.size() == 2);
}

// A balance file the menu of 0.5.0 wrote: every number was in it, moved or not.
TEST_CASE("settings: OncePerFight of an older version -- no limit is kept, once was the default and is today's")
{
    std::vector<std::string> notes;
    const std::string file = "[Balance]\nHoldSeconds = 3\nOncePerFight = false ; mine\nFallWaitSeconds = 20\n";
    const Settings none = ParseBalanceOver(Settings{}, file, notes);
    REQUIRE(none.raisesPerFight == 0);
    REQUIRE(ParseBalanceOver(Settings{}, "[Balance]\nOncePerFight = true\n", notes) == Settings{});
    REQUIRE(notes.empty());

    // Written again, the old line is gone and does not speak against the new.
    Settings five = none;
    five.raisesPerFight = 5;
    const std::string written = WithBalance(file, five);
    REQUIRE(written.find("OncePerFight") == std::string::npos);
    REQUIRE(written.find("HoldSeconds = 3\nFallWaitSeconds = 20\n") != std::string::npos);
    REQUIRE(ParseBalanceOver(Settings{}, written, notes) == five);
    REQUIRE(notes.empty());

    REQUIRE(ParseSettings("[Balance]\nOncePerFight = maybe\n", notes) == Settings{});
    REQUIRE(notes.size() == 1);
}

TEST_CASE("settings: a value the second file gets wrong leaves the first file's, with a note")
{
    std::vector<std::string> notes;
    const Settings base = ParseSettings("[Balance]\nHoldSeconds = 2\n", notes);
    const Settings over = ParseSettingsOver(base, "[Balance]\nHoldSeconds = soon\n", notes);
    REQUIRE(over.holdSeconds == 2.0);
    REQUIRE(notes.size() == 1);
    REQUIRE(AnyNoteNames(notes, "HoldSeconds"));
}

TEST_CASE("settings: the key that helps up is read by its name, X and the gamepad's A unless set")
{
    std::vector<std::string> notes;
    REQUIRE(KeyName(Settings{}.helpKey) == "X");
    REQUIRE(ButtonName(Settings{}.helpButton) == "A");
    const Settings read = ParseSettings("[Balance]\nHelpKey = left shift\nHelpButton = rb\n", notes);
    REQUIRE(notes.empty());
    REQUIRE(KeyName(read.helpKey) == "Left Shift");
    REQUIRE(ButtonName(read.helpButton) == "RB");
    const Settings none = ParseSettings("[Balance]\nHelpKey = none\nHelpButton = None\n", notes);
    REQUIRE(notes.empty());
    REQUIRE(none.helpKey == 0);
    REQUIRE(none.helpButton == 0);
}

TEST_CASE("settings: the help-up animations are on unless switched off")
{
    std::vector<std::string> notes;
    REQUIRE(Settings{}.animations);
    REQUIRE_FALSE(ParseSettings("[Balance]\nAnimations = false\n", notes).animations);
    REQUIRE(notes.empty());
}

TEST_CASE("settings: a key nobody knows leaves the default and says so")
{
    std::vector<std::string> notes;
    const Settings read = ParseSettings("[Balance]\nHelpKey = 45\nHelpButton = Z\n", notes);
    REQUIRE(read == Settings{});
    REQUIRE(notes.size() == 2);
    REQUIRE(AnyNoteNames(notes, "HelpKey"));
    REQUIRE(AnyNoteNames(notes, "HelpButton"));
}
