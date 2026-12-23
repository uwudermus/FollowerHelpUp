#include "core/Distances.h"

#include "core/Settings.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <format>

namespace fhu
{

namespace
{

[[nodiscard]] auto Find(const std::vector<FollowerDistance> &entries, std::string_view key)
{
    // Sorted by key: the place it is, or where it would go.
    return std::ranges::lower_bound(entries, key, {}, &FollowerDistance::key);
}

} // namespace

float Distances::For(std::string_view key, float iniDefault) const
{
    const auto it = Find(entries_, key);
    return it != entries_.end() && it->key == key ? it->runDistance : iniDefault;
}

bool Distances::Has(std::string_view key) const
{
    const auto it = Find(entries_, key);
    return it != entries_.end() && it->key == key;
}

void Distances::Set(std::string_view key, std::string_view name, float runDistance)
{
    if (key.empty())
        return;
    // Not a number is no distance at all: nobody runs it.
    const float held = std::isfinite(runDistance) ? std::clamp(runDistance, kRunDistanceMin, kRunDistanceMax) : 0.0f;
    const auto it = Find(entries_, key);
    if (it != entries_.end() && it->key == key)
    {
        entries_[static_cast<std::size_t>(it - entries_.begin())] = {std::string(key), std::string(name), held};
        return;
    }
    entries_.insert(entries_.begin() + (it - entries_.begin()), {std::string(key), std::string(name), held});
}

void Distances::Clear()
{
    entries_.clear();
    helpPlayer = true;
    playerHelps = true;
    ownFall = true;
    glow = false;
}

bool IsNearPlayer(float distance) noexcept
{
    // Written this way round so that a distance that is not a number is not
    // near.
    return distance >= 0.0f && distance <= kNearPlayerUnits;
}

int RunDistanceStep(float units)
{
    if (!(units > 0.0f))
        return 0;
    const int nearest = static_cast<int>(std::lround(units / kRunDistanceStep));
    return std::clamp(nearest, 1, kRunDistanceSteps);
}

float RunDistanceAtStep(int step)
{
    return static_cast<float>(std::clamp(step, 0, kRunDistanceSteps)) * kRunDistanceStep;
}

std::string RunDistanceLabel(float units)
{
    if (!(units > 0.0f))
        return "Off";
    return std::format("{} ({})", std::lround(units), RunDistanceMetres(units));
}

std::string RunDistanceMetres(float units)
{
    if (!(units > 0.0f))
        return "Off";
    constexpr double kMetresPerUnit = 0.0143;
    // A distance is never shown as none.
    return std::format("{} m", (std::max)(1L, std::lround(units * kMetresPerUnit)));
}

std::string DistancesToJson(const Distances &distances)
{
    nlohmann::json followers = nlohmann::json::array();
    for (const FollowerDistance &entry : distances.Entries())
        followers.push_back({{"key", entry.key}, {"name", entry.name}, {"runDistance", entry.runDistance}});
    const nlohmann::json root = {{"followers", std::move(followers)}, {"helpPlayer", distances.helpPlayer},
                                {"playerHelps", distances.playerHelps}, {"fallInsteadOfDying", distances.ownFall},
                                {"helpGlow", distances.glow}};
    // A name that is not UTF-8 (a mod's follower, a code page) is written
    // with its bad bytes replaced rather than thrown over: this runs while
    // the game saves.
    return root.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::optional<Distances> DistancesFromJson(std::string_view json)
{
    const nlohmann::json root = nlohmann::json::parse(json, nullptr, /*allow_exceptions*/ false);
    if (root.is_discarded() || !root.is_object())
        return std::nullopt;

    Distances distances;
    if (const auto help = root.find("helpPlayer"); help != root.end() && help->is_boolean())
        distances.helpPlayer = help->get<bool>();
    if (const auto helps = root.find("playerHelps"); helps != root.end() && helps->is_boolean())
        distances.playerHelps = helps->get<bool>();
    // Not "ownFall", the key until 0.5.0: off by default then, so an "off"
    // there was no choice of the player's (tests/test_distances.cpp).
    if (const auto own = root.find("fallInsteadOfDying"); own != root.end() && own->is_boolean())
        distances.ownFall = own->get<bool>();
    // Not "glow", the key until 0.6.0: on by default then, so an "on" there was
    // no choice of the player's (tests/test_distances.cpp).
    if (const auto glow = root.find("helpGlow"); glow != root.end() && glow->is_boolean())
        distances.glow = glow->get<bool>();
    const auto followers = root.find("followers");
    if (followers == root.end())
        return distances;
    if (!followers->is_array())
        return std::nullopt;

    for (const nlohmann::json &entry : *followers)
    {
        if (!entry.is_object())
            continue;
        const auto key = entry.find("key");
        const auto distance = entry.find("runDistance");
        if (key == entry.end() || !key->is_string() || distance == entry.end() || !distance->is_number())
            continue;
        const auto name = entry.find("name");
        distances.Set(key->get<std::string>(), name != entry.end() && name->is_string() ? name->get<std::string>() : "",
                      distance->get<float>());
    }
    return distances;
}

} // namespace fhu
