// Adapted from Follower Pawns' parser of the same name (ours), trimmed to this mod's keys.
#include "core/Settings.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <format>
#include <optional>
#include <system_error>

namespace fhu
{
namespace
{

[[nodiscard]] std::string_view Trim(std::string_view s) noexcept
{
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r'; };
    while (!s.empty() && space(s.front()))
        s.remove_prefix(1);
    while (!s.empty() && space(s.back()))
        s.remove_suffix(1);
    return s;
}

[[nodiscard]] char Lower(char c) noexcept
{
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

// Whatever its case: a player types "defaultrundistance" as readily as the name.
[[nodiscard]] bool SameText(std::string_view a, std::string_view b) noexcept
{
    return std::ranges::equal(a, b, [](char x, char y) { return Lower(x) == Lower(y); });
}

[[nodiscard]] std::optional<double> ReadNumber(std::string_view s) noexcept
{
    double value = 0.0;
    const char *end = s.data() + s.size();
    const auto [stopped, error] = std::from_chars(s.data(), end, value);
    if (error != std::errc{} || stopped != end || !std::isfinite(value))
        return std::nullopt;
    return value;
}

// Each reader below takes the value's text and either sets the field and
// returns true, or says why not and leaves the field as it was.

[[nodiscard]] bool Switch(bool &into, std::string_view value, std::string &why)
{
    for (const std::string_view yes : {"true", "yes", "on", "1"})
        if (SameText(value, yes))
            return into = true, true;
    for (const std::string_view no : {"false", "no", "off", "0"})
        if (SameText(value, no))
            return into = false, true;
    why = "expected true or false";
    return false;
}

[[nodiscard]] bool LogLevel(std::string &into, std::string_view value, std::string &why)
{
    for (const std::string_view level : {"debug", "info", "warn", "error"})
        if (SameText(value, level))
            return into = level, true;
    why = "expected debug, info, warn or error";
    return false;
}

// A run distance: what the menu's slider offers, 0 to 3072.
[[nodiscard]] bool RunDistance(float &into, std::string_view value, std::string &why)
{
    const auto number = ReadNumber(value);
    if (!number)
        return why = "not a number", false;
    if (*number < kRunDistanceMin || *number > kRunDistanceMax)
        return why = std::format("must be between {} and {}", kRunDistanceMin, kRunDistanceMax), false;
    into = static_cast<float>(*number);
    return true;
}

// A number of the balance: one outside its range is brought to the nearest
// end of it and said so, and still counts as read.
template <class T>
[[nodiscard]] bool Held(T &into, std::string_view value, double least, double most, std::string &why,
                        std::vector<std::string> &notes, std::string_view key)
{
    const auto number = ReadNumber(value);
    if (!number)
        return why = "not a number", false;
    const double held = std::clamp(*number, least, most);
    if (held != *number)
        notes.push_back(std::format("[Balance] {} = {} is outside {} to {} -- {} is used", key, value, least, most,
                                    held));
    into = static_cast<T>(held);
    return true;
}

// A key or a button by its name; `code` is what the name stands for, -1 for
// none known.
[[nodiscard]] bool Named(int &into, int code, std::string &why)
{
    if (code < 0)
        return why = "no such key; the menu's list has the names", false;
    into = code;
    return true;
}

// OncePerFight, the limit until 0.6.0. "true" was the default then, and the
// menu wrote it with every other number, so it is no choice of the player's:
// today's limit stands. "false" was one.
[[nodiscard]] bool OldOncePerFight(int &into, std::string_view value, std::string &why)
{
    bool once = true;
    if (!Switch(once, value, why))
        return false;
    if (!once)
        into = 0;
    return true;
}

struct Entry
{
    std::string_view section;
    std::string_view key;
    bool (*read)(Settings &, std::string_view value, std::string &why, std::vector<std::string> &notes);
    // The value as the file would say it; only for what the menu saves
    // (WithBalance).
    std::string (*write)(const Settings &) = nullptr;
    bool old = false; // a key of an older version: read, never written
};

// A number as a player would type it: 3, not 3.000000; 4.5.
template <class T>
[[nodiscard]] std::string Said(T number)
{
    return std::format("{}", number);
}

// Every setting there is: where it lives in the file and what it accepts.
// A key added to Settings is added here and to assets/FollowerHelpUp.ini,
// and tests/test_settings.cpp holds the three to each other.
constexpr Entry kEntries[] = {
    {"General", "Enabled", [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) { return Switch(s.enabled, v, why); }},
    {"General", "LogLevel",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) { return LogLevel(s.logLevel, v, why); }},

    {"HelpUp", "DefaultRunDistance",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) { return RunDistance(s.defaultRunDistance, v, why); }},

    {"Balance", "HoldSeconds",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.holdSeconds, v, 0.5, 10.0, why, n, "HoldSeconds");
     },
     [](const Settings &s) { return Said(s.holdSeconds); }},
    {"Balance", "RaiseHealthPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.raiseHealthPercent, v, 5.0, 90.0, why, n, "RaiseHealthPercent");
     },
     [](const Settings &s) { return Said(s.raiseHealthPercent); }},
    {"Balance", "StaminaCostPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.staminaCostPercent, v, 0.0, 100.0, why, n, "StaminaCostPercent");
     },
     [](const Settings &s) { return Said(s.staminaCostPercent); }},
    {"Balance", "CoverPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.coverPercent, v, 0.0, 100.0, why, n, "CoverPercent");
     },
     [](const Settings &s) { return Said(s.coverPercent); }},
    {"Balance", "RetreatHealthPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.retreatHealthPercent, v, 0.0, 90.0, why, n, "RetreatHealthPercent");
     },
     [](const Settings &s) { return Said(s.retreatHealthPercent); }},
    {"Balance", "RestSeconds",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.restSeconds, v, 0.0, 30.0, why, n, "RestSeconds");
     },
     [](const Settings &s) { return Said(s.restSeconds); }},
    {"Balance", "RaisesPerFight",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.raisesPerFight, v, 0.0, 10.0, why, n, "RaisesPerFight");
     },
     [](const Settings &s) { return Said(s.raisesPerFight); }},
    {"Balance", "OncePerFight",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) {
         return OldOncePerFight(s.raisesPerFight, v, why);
     },
     nullptr, true},
    {"Balance", "StayDown",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) {
         return Switch(s.stayDown, v, why);
     },
     [](const Settings &s) { return std::string{s.stayDown ? "true" : "false"}; }},
    {"Balance", "FallWaitSeconds",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.fallWaitSeconds, v, 5.0, 60.0, why, n, "FallWaitSeconds");
     },
     [](const Settings &s) { return Said(s.fallWaitSeconds); }},
    {"Balance", "Animations",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) {
         return Switch(s.animations, v, why);
     },
     [](const Settings &s) { return std::string{s.animations ? "true" : "false"}; }},
    {"Balance", "HelpKey",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) {
         return Named(s.helpKey, KeyNamed(v), why);
     },
     [](const Settings &s) { return std::string{KeyName(s.helpKey)}; }},
    {"Balance", "HelpButton",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) {
         return Named(s.helpButton, ButtonNamed(v), why);
     },
     [](const Settings &s) { return std::string{ButtonName(s.helpButton)}; }},
    {"Balance", "GoldSeconds",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.goldSeconds, v, 5.0, 180.0, why, n, "GoldSeconds");
     },
     [](const Settings &s) { return Said(s.goldSeconds); }},
    {"Balance", "RedSeconds",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.redSeconds, v, 10.0, 300.0, why, n, "RedSeconds");
     },
     [](const Settings &s) { return Said(s.redSeconds); }},
    {"Balance", "RedHoldSeconds",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.redHoldSeconds, v, 0.5, 30.0, why, n, "RedHoldSeconds");
     },
     [](const Settings &s) { return Said(s.redHoldSeconds); }},
    {"Balance", "WoundHealth",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.woundHealth, v, 0.0, 200.0, why, n, "WoundHealth");
     },
     [](const Settings &s) { return Said(s.woundHealth); }},
    {"Balance", "WoundHours",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.woundHours, v, 1.0, 168.0, why, n, "WoundHours");
     },
     [](const Settings &s) { return Said(s.woundHours); }},
    {"Balance", "WoundCapPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.woundCapPercent, v, 0.0, 90.0, why, n, "WoundCapPercent");
     },
     [](const Settings &s) { return Said(s.woundCapPercent); }},
    {"Balance", "Faint1Percent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.faintPercent1, v, 0.0, 100.0, why, n, "Faint1Percent");
     },
     [](const Settings &s) { return Said(s.faintPercent1); }},
    {"Balance", "Faint2Percent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.faintPercent2, v, 0.0, 100.0, why, n, "Faint2Percent");
     },
     [](const Settings &s) { return Said(s.faintPercent2); }},
    {"Balance", "Faint3Percent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.faintPercent3, v, 0.0, 100.0, why, n, "Faint3Percent");
     },
     [](const Settings &s) { return Said(s.faintPercent3); }},
    {"Balance", "GoldHoldSeconds",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.goldHoldSeconds, v, 0.5, 30.0, why, n, "GoldHoldSeconds");
     },
     [](const Settings &s) { return Said(s.goldHoldSeconds); }},
    {"Balance", "DownHealthPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.downHealthPercent, v, 1.0, 100.0, why, n, "DownHealthPercent");
     },
     [](const Settings &s) { return Said(s.downHealthPercent); }},
    {"Balance", "PlayerFall",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) { return Switch(s.playerFall, v, why); },
     [](const Settings &s) { return std::string{s.playerFall ? "true" : "false"}; }},
    {"Balance", "SelfRevive",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) { return Switch(s.selfRevive, v, why); },
     [](const Settings &s) { return std::string{s.selfRevive ? "true" : "false"}; }},
    {"Balance", "SelfReviveSeconds",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.selfReviveSeconds, v, 0.5, 60.0, why, n, "SelfReviveSeconds");
     },
     [](const Settings &s) { return Said(s.selfReviveSeconds); }},
    {"Balance", "SelfReviveHealthPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.selfReviveHealthPercent, v, 5.0, 100.0, why, n, "SelfReviveHealthPercent");
     },
     [](const Settings &s) { return Said(s.selfReviveHealthPercent); }},
    {"Balance", "StandAfterFight",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) { return Switch(s.standAfterFight, v, why); },
     [](const Settings &s) { return std::string{s.standAfterFight ? "true" : "false"}; }},
    {"Balance", "CrawlAway",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) { return Switch(s.crawlAway, v, why); },
     [](const Settings &s) { return std::string{s.crawlAway ? "true" : "false"}; }},
    {"Balance", "HoldKeyToHelp",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) { return Switch(s.holdToHelp, v, why); },
     [](const Settings &s) { return std::string{s.holdToHelp ? "true" : "false"}; }},
    {"Balance", "DockCorner",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.dockCorner, v, 0.0, 3.0, why, n, "DockCorner");
     },
     [](const Settings &s) { return Said(s.dockCorner); }},
    {"Balance", "DockXPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.dockXPercent, v, 0.0, 40.0, why, n, "DockXPercent");
     },
     [](const Settings &s) { return Said(s.dockXPercent); }},
    {"Balance", "DockYPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.dockYPercent, v, 0.0, 60.0, why, n, "DockYPercent");
     },
     [](const Settings &s) { return Said(s.dockYPercent); }},
    {"Balance", "DockSizePercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.dockSizePercent, v, 40.0, 150.0, why, n, "DockSizePercent");
     },
     [](const Settings &s) { return Said(s.dockSizePercent); }},
    {"Balance", "RingSizePercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &n) {
         return Held(s.ringSizePercent, v, 50.0, 250.0, why, n, "RingSizePercent");
     },
     [](const Settings &s) { return Said(s.ringSizePercent); }},
    {"Balance", "DownStages",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) {
         return Switch(s.downStages, v, why);
     },
     [](const Settings &s) { return std::string{s.downStages ? "true" : "false"}; }},
    {"Balance", "WoundIsPercent",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) {
         return Switch(s.woundIsPercent, v, why);
     },
     [](const Settings &s) { return std::string{s.woundIsPercent ? "true" : "false"}; }},
    {"Balance", "FollowersDie",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) {
         return Switch(s.followersDie, v, why);
     },
     [](const Settings &s) { return std::string{s.followersDie ? "true" : "false"}; }},
    {"Balance", "Ragdoll",
     [](Settings &s, std::string_view v, std::string &why, std::vector<std::string> &) {
         return Switch(s.ragdoll, v, why);
     },
     [](const Settings &s) { return std::string{s.ragdoll ? "true" : "false"}; }},
};

// The section's name as the table spells it, or nothing for one it does not
// have.
[[nodiscard]] std::string_view KnownSection(std::string_view name) noexcept
{
    for (const Entry &entry : kEntries)
        if (SameText(entry.section, name))
            return entry.section;
    return {};
}

} // namespace

Settings ParseSettings(std::string_view iniText, std::vector<std::string> &notes)
{
    return ParseSettingsOver(Settings{}, iniText, notes);
}

Settings ParseSettingsOver(Settings settings, std::string_view iniText, std::vector<std::string> &notes)
{

    // Notepad's "UTF-8 with BOM" puts three bytes in front of the first line.
    if (iniText.starts_with("\xEF\xBB\xBF"))
        iniText.remove_prefix(3);

    enum class In
    {
        Nothing, // before the first [Section]
        Known,
        Unknown, // a section this build has no settings in: its lines are skipped
    };
    In in = In::Nothing;
    std::string_view section;

    int lineNumber = 0;
    while (!iniText.empty())
    {
        const auto newline = iniText.find('\n');
        std::string_view line = iniText.substr(0, newline);
        iniText.remove_prefix(newline == std::string_view::npos ? iniText.size() : newline + 1);
        ++lineNumber;

        // A comment runs from ; or # to the end of the line, wherever it starts.
        line = Trim(line.substr(0, line.find_first_of(";#")));
        if (line.empty())
            continue;

        if (line.front() == '[' && line.back() == ']')
        {
            const std::string_view name = Trim(line.substr(1, line.size() - 2));
            section = KnownSection(name);
            in = section.empty() ? In::Unknown : In::Known;
            if (in == In::Unknown)
                notes.push_back(
                    std::format("line {}: unknown section [{}] -- its lines are skipped", lineNumber, name));
            continue;
        }

        const auto equals = line.find('=');
        const std::string_view key = Trim(line.substr(0, equals));
        if (equals == std::string_view::npos || key.empty())
        {
            notes.push_back(std::format("line {}: neither a [Section] nor Key = value: {}", lineNumber, line));
            continue;
        }
        const std::string_view value = Trim(line.substr(equals + 1));

        if (in == In::Unknown)
            continue;
        if (in == In::Nothing)
        {
            notes.push_back(std::format("line {}: {} is outside any section -- skipped", lineNumber, key));
            continue;
        }

        const auto entry = std::ranges::find_if(
            kEntries, [&](const Entry &e) { return e.section == section && SameText(e.key, key); });
        if (entry == std::end(kEntries))
        {
            notes.push_back(std::format("line {}: [{}] has no setting {} -- skipped", lineNumber, section, key));
            continue;
        }

        std::string why;
        if (!entry->read(settings, value, why, notes))
            notes.push_back(std::format("line {}: [{}] {} = {} -- {}; the value before it stands", lineNumber, section,
                                        entry->key, value, why));
    }

    return settings;
}

Settings ParseBalanceOver(Settings settings, std::string_view iniText, std::vector<std::string> &notes)
{
    CopyBalance(settings, ParseSettingsOver(settings, iniText, notes));
    return settings;
}

void CopyBalance(Settings &to, const Settings &from) noexcept
{
    to.holdSeconds = from.holdSeconds;
    to.raiseHealthPercent = from.raiseHealthPercent;
    to.staminaCostPercent = from.staminaCostPercent;
    to.coverPercent = from.coverPercent;
    to.retreatHealthPercent = from.retreatHealthPercent;
    to.restSeconds = from.restSeconds;
    to.raisesPerFight = from.raisesPerFight;
    to.stayDown = from.stayDown;
    to.fallWaitSeconds = from.fallWaitSeconds;
    to.animations = from.animations;
    to.helpKey = from.helpKey;
    to.helpButton = from.helpButton;
    CopyStages(to, from);
}

void CopyStages(Settings &to, const Settings &from) noexcept
{
    to.downStages = from.downStages;
    to.goldSeconds = from.goldSeconds;
    to.redSeconds = from.redSeconds;
    to.redHoldSeconds = from.redHoldSeconds;
    to.woundHealth = from.woundHealth;
    to.woundIsPercent = from.woundIsPercent;
    to.woundHours = from.woundHours;
    to.woundCapPercent = from.woundCapPercent;
    to.faintPercent1 = from.faintPercent1;
    to.faintPercent2 = from.faintPercent2;
    to.faintPercent3 = from.faintPercent3;
    to.followersDie = from.followersDie;
    to.ragdoll = from.ragdoll;
    to.ringSizePercent = from.ringSizePercent;
    to.holdToHelp = from.holdToHelp;
    to.crawlAway = from.crawlAway;
    to.standAfterFight = from.standAfterFight;
    to.goldHoldSeconds = from.goldHoldSeconds;
    to.downHealthPercent = from.downHealthPercent;
    to.playerFall = from.playerFall;
    to.selfRevive = from.selfRevive;
    to.selfReviveSeconds = from.selfReviveSeconds;
    to.selfReviveHealthPercent = from.selfReviveHealthPercent;

    to.dockCorner = from.dockCorner;
    to.dockXPercent = from.dockXPercent;
    to.dockYPercent = from.dockYPercent;
    to.dockSizePercent = from.dockSizePercent;

}

std::string WithBalance(std::string_view iniText, const Settings &settings)
{
    // The file's own line end, for the lines added to it.
    const std::string_view lineEnd = iniText.find("\r\n") != std::string_view::npos ? "\r\n" : "\n";

    struct Line
    {
        std::string text; // without its line end
        std::string end;  // "\r\n", "\n", or nothing for a last line cut short
        bool gone = false; // an old key's
    };
    std::vector<Line> lines;
    for (std::string_view rest = iniText; !rest.empty();)
    {
        const auto newline = rest.find('\n');
        std::string_view text = rest.substr(0, newline);
        std::string end = newline == std::string_view::npos ? "" : "\n";
        if (!end.empty() && text.ends_with('\r'))
        {
            text.remove_suffix(1);
            end = "\r\n";
        }
        lines.push_back({std::string{text}, std::move(end)});
        rest.remove_prefix(newline == std::string_view::npos ? rest.size() : newline + 1);
    }

    bool written[std::size(kEntries)] = {};
    bool inBalance = false;
    // After which line the keys the text lacks go: the last line of the last
    // [Balance] that says anything.
    std::size_t lastOfBalance = lines.size();
    for (std::size_t i = 0; i < lines.size(); ++i)
    {
        std::string_view whole = lines[i].text;
        if (i == 0 && whole.starts_with("\xEF\xBB\xBF"))
            whole.remove_prefix(3);
        const auto commentAt = whole.find_first_of(";#");
        const std::string_view said = Trim(whole.substr(0, commentAt));
        if (!said.empty() && said.front() == '[' && said.back() == ']')
        {
            inBalance = SameText(Trim(said.substr(1, said.size() - 2)), "Balance");
            if (inBalance)
                lastOfBalance = i;
            continue;
        }
        if (!inBalance)
            continue;
        if (!Trim(whole).empty())
            lastOfBalance = i;
        const auto equals = said.find('=');
        if (equals == std::string_view::npos)
            continue;
        const std::string_view key = Trim(said.substr(0, equals));
        for (std::size_t e = 0; e < std::size(kEntries); ++e)
        {
            const Entry &entry = kEntries[e];
            if (entry.section != "Balance" || !SameText(entry.key, key))
                continue;
            if (entry.old)
            {
                lines[i].gone = true;
                break;
            }
            // Up to the = as it was typed, the value, and the comment after it.
            const std::string &text = lines[i].text;
            const auto textEquals = text.find('=');
            const auto textComment = text.find_first_of(";#", textEquals);
            std::string fresh = text.substr(0, textEquals + 1) + " " + entry.write(settings);
            if (textComment != std::string::npos)
                fresh += " " + text.substr(textComment);
            lines[i].text = std::move(fresh);
            written[e] = true;
            // `key` looked into the line just replaced: it is gone now.
            break;
        }
    }

    std::vector<Line> missing;
    for (std::size_t e = 0; e < std::size(kEntries); ++e)
        if (const Entry &entry = kEntries[e]; entry.write && entry.section == "Balance" && !written[e])
            missing.push_back({std::format("{} = {}", entry.key, entry.write(settings)), std::string{lineEnd}});
    if (!missing.empty())
    {
        if (lastOfBalance == lines.size())
        {
            // No [Balance] at all: at the end, a blank line after what is there.
            if (!lines.empty())
            {
                if (lines.back().end.empty())
                    lines.back().end = lineEnd;
                lines.push_back({"", std::string{lineEnd}});
            }
            lines.push_back({"[Balance]", std::string{lineEnd}});
            lastOfBalance = lines.size() - 1;
        }
        if (lines[lastOfBalance].end.empty())
            lines[lastOfBalance].end = lineEnd;
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(lastOfBalance) + 1, missing.begin(), missing.end());
    }

    std::string out;
    out.reserve(iniText.size() + 256);
    for (const Line &line : lines)
        if (!line.gone)
            out.append(line.text).append(line.end);
    return out;
}

} // namespace fhu
