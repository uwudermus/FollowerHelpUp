#include "game/Settings.h"

#include "game/Log.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>
#include <vector>

namespace fhu::game
{

namespace
{

// Relative to the process, which the game runs from its own root; under MO2
// the virtual file system resolves it to whichever mod supplies the file,
// same as the .dll itself.
constexpr const char *kIniPath = "Data/SKSE/Plugins/FollowerHelpUp.ini";
// The menu's balance, in a file of its own that no release ships: an update
// that replaces FollowerHelpUp.ini leaves it alone (2026-12-15: installing a
// test build put a player's balance back to the defaults). Read over the
// ini; what it says wins.
constexpr const char *kBalancePath = "Data/SKSE/Plugins/FollowerHelpUp_Balance.ini";
constexpr const char *kBalanceHeader =
    "; Follower Help Up: the balance set in the menu (page \"Follower Help Up / Settings\").\n"
    "; Written by the menu, read after FollowerHelpUp.ini: what is here wins over\n"
    "; its [Balance]. No release ships this file, so an update leaves it alone.\n"
    "; Delete it to go back to FollowerHelpUp.ini's [Balance].\n";

// The whole text of `path`, or nothing when it is not there. `whole` is false
// when it is there but could not be read to its end (locked by another
// program, say).
std::optional<std::string> ReadAll(const char *path, bool &whole)
{
    whole = true;
    std::error_code missing;
    const auto size = std::filesystem::file_size(path, missing);
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        whole = missing.operator bool();
        return std::nullopt;
    }
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    whole = !missing && text.size() == size;
    return text;
}

Settings g_settings;
// FollowerHelpUp_Balance.ini was there at the last load and could not be read
// whole (another program had it open): the mod runs without it, and the menu
// does not write it before it has been read -- written from the ini's numbers
// it would lose the player's.
bool g_balanceUnread = false;

[[nodiscard]] log::Level LevelOf(std::string_view name) noexcept
{
    if (name == "debug")
        return log::Level::Debug;
    if (name == "warn")
        return log::Level::Warn;
    if (name == "error")
        return log::Level::Error;
    return log::Level::Info;
}

} // namespace

const Settings &CurrentSettings()
{
    return g_settings;
}

void LoadSettings()
{
    // Whatever the last file said, this one is announced: a level of "error"
    // must not hide the line that says the file was read at all.
    log::SetLevel(log::Level::Info);

    std::vector<std::string> notes;
    Settings fresh;
    std::ifstream file(kIniPath, std::ios::binary);
    if (file)
    {
        const std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        fresh = ParseSettings(text, notes);
        log::info("settings: read {}", kIniPath);
    }
    else
    {
        log::info("settings: no {} -- running on the defaults", kIniPath);
    }
    for (const std::string &note : notes)
        log::warn("settings: {}", note);
    notes.clear();
    bool whole = true;
    const auto balance = ReadAll(kBalancePath, whole);
    g_balanceUnread = !whole;
    if (!whole)
        log::warn("settings: {} is there but could not be read whole (open in another program?) -- running on the "
                  "ini's balance; the menu will not write it before it has been read",
                  kBalancePath);
    else if (balance)
    {
        fresh = ParseBalanceOver(fresh, *balance, notes);
        log::info("settings: read {} over it (the menu's balance)", kBalancePath);
        for (const std::string &note : notes)
            log::warn("settings: {}: {}", kBalancePath, note);
    }
    log::info("settings: the mod is {}, log level {}, default run distance {:.0f}",
              fresh.enabled ? "on" : "OFF (Enabled = false)", fresh.logLevel, fresh.defaultRunDistance);

    g_settings = std::move(fresh);
    log::SetLevel(LevelOf(g_settings.logLevel));
}

bool SaveBalance(const Settings &balance)
{
    // Not read at the load: read now, and the player's numbers taken over
    // the slider's change, which is not written -- it was made on numbers
    // that were not theirs.
    if (g_balanceUnread)
    {
        bool whole = true;
        const auto text = ReadAll(kBalancePath, whole);
        if (whole)
            g_balanceUnread = false;
        if (whole && text)
        {
            std::vector<std::string> notes;
            g_settings = ParseBalanceOver(g_settings, *text, notes);
            for (const std::string &note : notes)
                log::warn("settings: {}: {}", kBalancePath, note);
            log::warn("settings: {} read now -- its numbers taken; this change is NOT written, as it was made on the "
                      "ini's numbers: make it again",
                      kBalancePath);
            return false;
        }
    }
    CopyBalance(g_settings, balance);

    // There and not read whole (locked by another program, say): written
    // from what was read it would lose what the player wrote into it.
    // Missing, it starts from a header that says what it is.
    bool whole = true;
    const auto text = ReadAll(kBalancePath, whole);
    if (!whole)
    {
        log::warn("settings: {} could not be read whole -- the menu's balance is NOT written, so as not to lose "
                  "what is in it; it holds until a save is loaded",
                  kBalancePath);
        return false;
    }
    const std::string fresh = WithBalance(text ? *text : std::string{kBalanceHeader}, g_settings);
    std::ofstream out(kBalancePath, std::ios::binary | std::ios::trunc);
    if (out)
        out.write(fresh.data(), static_cast<std::streamsize>(fresh.size()));
    const bool wrote = out && out.flush();
    if (wrote)
        log::info("settings: the menu's balance written to {}", kBalancePath);
    else
        log::warn("settings: the menu's balance could NOT be written to {} -- it holds until a save is loaded",
                  kBalancePath);
    return wrote;
}

} // namespace fhu::game
