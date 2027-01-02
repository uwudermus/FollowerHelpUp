#include "core/Falls.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>

namespace fhu
{

double StageSeconds(FallStage stage, const Settings &settings) noexcept
{
    return stage == FallStage::Red ? settings.redSeconds : settings.goldSeconds;
}

FallClock BeginFall(FallStage stage, const Settings &settings) noexcept
{
    return {stage, StageSeconds(stage, settings)};
}

FallEvent StepFall(FallClock &clock, double seconds, bool attended, const Settings &settings) noexcept
{
    // A slider moved to less while they lie there counts at once.
    clock.left = (std::min)(clock.left, StageSeconds(clock.stage, settings));
    if (attended || !(seconds > 0.0))
        return FallEvent::None;
    clock.left -= seconds;
    if (clock.left > 1e-9)
        return FallEvent::None;
    if (clock.stage == FallStage::Gold)
    {
        clock = BeginFall(FallStage::Red, settings);
        return FallEvent::TurnedRed;
    }
    clock.left = 0.0;
    return FallEvent::Expired;
}

float FaintChance(int wounds, const Settings &settings) noexcept
{
    if (wounds <= 0)
        return 0.0f;
    const float chance = wounds == 1   ? settings.faintPercent1
                         : wounds == 2 ? settings.faintPercent2
                                       : settings.faintPercent3;
    return std::clamp(chance, 0.0f, 100.0f);
}

bool Faints(int wounds, float roll, const Settings &settings) noexcept
{
    return roll < FaintChance(wounds, settings);
}

bool WasHealed(float before, float now, float maxHealth) noexcept
{
    if (!std::isfinite(before) || !std::isfinite(now) || !(maxHealth > 0.0f))
        return false;
    // Natural regeneration gives under one percent a second, and a look comes
    // twice a second.
    return now - before >= (std::max)(15.0f, 0.10f * maxHealth);
}

const Wounds::Bearer *Wounds::Find(std::string_view key) const noexcept
{
    const auto at = std::ranges::find(bearers_, key, &Bearer::key);
    return at == bearers_.end() ? nullptr : &*at;
}

void Wounds::Add(const std::string &key, const std::string &name, double nowHours, const Settings &settings)
{
    if (key.empty() || !(settings.woundHealth > 0.0f))
        return;
    auto at = std::ranges::find(bearers_, key, &Bearer::key);
    if (at == bearers_.end())
        at = bearers_.insert(bearers_.end(), Bearer{key, name, {}});
    at->name = name;
    at->wounds.push_back({settings.woundHealth, settings.woundIsPercent, nowHours + settings.woundHours});
}

bool Wounds::Expire(double nowHours)
{
    std::size_t gone = 0;
    for (Bearer &one : bearers_)
        gone += std::erase_if(one.wounds, [nowHours](const Wound &w) { return !(w.until > nowHours); });
    std::erase_if(bearers_, [](const Bearer &one) { return one.wounds.empty(); });
    return gone != 0;
}

void Wounds::Forget(std::string_view key)
{
    std::erase_if(bearers_, [key](const Bearer &one) { return one.key == key; });
}

int Wounds::Count(std::string_view key) const noexcept
{
    const Bearer *one = Find(key);
    return one ? static_cast<int>(one->wounds.size()) : 0;
}

float Wounds::Total(std::string_view key, float maxHealth, const Settings &settings) const noexcept
{
    const Bearer *one = Find(key);
    if (!one || !(maxHealth > 0.0f))
        return 0.0f;
    float sum = 0.0f;
    for (const Wound &w : one->wounds)
        sum += w.percent ? w.amount * maxHealth / 100.0f : w.amount;
    return std::clamp(sum, 0.0f, maxHealth * settings.woundCapPercent / 100.0f);
}

double Wounds::NextHeals(std::string_view key, double nowHours) const noexcept
{
    const Bearer *one = Find(key);
    if (!one || one->wounds.empty())
        return 0.0;
    return (std::max)(0.0, std::ranges::min_element(one->wounds, {}, &Wound::until)->until - nowHours);
}

std::string Wounds::ToJson() const
{
    nlohmann::json all = nlohmann::json::array();
    for (const Bearer &one : bearers_)
    {
        nlohmann::json wounds = nlohmann::json::array();
        for (const Wound &w : one.wounds)
            wounds.push_back({{"amount", w.amount}, {"percent", w.percent}, {"until", w.until}});
        all.push_back({{"key", one.key}, {"name", one.name}, {"wounds", std::move(wounds)}});
    }
    // A name in another code page must not make a save throw.
    return all.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

std::optional<Wounds> Wounds::FromJson(std::string_view text)
{
    const auto all = nlohmann::json::parse(text, nullptr, /*allow_exceptions*/ false);
    if (!all.is_array())
        return std::nullopt;
    Wounds read;
    for (const auto &one : all)
    {
        if (!one.is_object() || !one.contains("key") || !one["key"].is_string() || !one.contains("wounds") ||
            !one["wounds"].is_array())
            return std::nullopt;
        Bearer bearer;
        bearer.key = one["key"].get<std::string>();
        if (one.contains("name") && one["name"].is_string())
            bearer.name = one["name"].get<std::string>();
        for (const auto &w : one["wounds"])
        {
            if (!w.is_object() || !w.contains("amount") || !w["amount"].is_number() || !w.contains("until") ||
                !w["until"].is_number())
                return std::nullopt;
            const bool percent = w.contains("percent") && w["percent"].is_boolean() && w["percent"].get<bool>();
            bearer.wounds.push_back({w["amount"].get<float>(), percent, w["until"].get<double>()});
        }
        if (!bearer.key.empty() && !bearer.wounds.empty())
            read.bearers_.push_back(std::move(bearer));
    }
    return read;
}

} // namespace fhu
