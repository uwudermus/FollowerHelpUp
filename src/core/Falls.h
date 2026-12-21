#pragma once
// Ultimo Aliento, added to Follower Help Up: what a fall of a follower's comes
// to. Two stages: gold, kneeling, and red, unconscious and dying. The clock of
// each stands still while somebody is by them. Every fall leaves a wound, less
// maximum health for some hours of the game's time; the more wounds, the
// likelier the next fall is red from the start. No Skyrim.

#include "core/Settings.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fhu
{

enum class FallStage : std::uint8_t
{
    Gold,
    Red,
};

struct FallClock
{
    FallStage stage{FallStage::Gold};
    double left{0.0}; // seconds
};

enum class FallEvent : std::uint8_t
{
    None,
    TurnedRed, // nobody came to a gold one in time
    Expired,   // nobody came to a red one in time
};

[[nodiscard]] double StageSeconds(FallStage stage, const Settings &settings) noexcept;
[[nodiscard]] FallClock BeginFall(FallStage stage, const Settings &settings) noexcept;
// `seconds` more have passed. `attended`: somebody is by them, and the clock waits.
[[nodiscard]] FallEvent StepFall(FallClock &clock, double seconds, bool attended, const Settings &settings) noexcept;

// The chance, 0 to 100, that a fall is red at once, by the wounds carried into it.
[[nodiscard]] float FaintChance(int wounds, const Settings &settings) noexcept;
// `roll`: 0 up to but not 100.
[[nodiscard]] bool Faints(int wounds, float roll, const Settings &settings) noexcept;

// Health that came back in one look was given (a spell, a potion), not grown.
[[nodiscard]] bool WasHealed(float before, float now, float maxHealth) noexcept;

struct Wound
{
    float amount{0.0f};
    bool percent{false}; // of maximum health, instead of points
    double until{0.0};   // hours of the game's calendar
    friend bool operator==(const Wound &, const Wound &) = default;
};

class Wounds
{
  public:
    void Add(const std::string &key, const std::string &name, double nowHours, const Settings &settings);
    // Those whose time is over, gone. True if any went.
    bool Expire(double nowHours);
    void Forget(std::string_view key);
    void Clear() noexcept { bearers_.clear(); }
    [[nodiscard]] bool Empty() const noexcept { return bearers_.empty(); }
    [[nodiscard]] int Count(std::string_view key) const noexcept;
    // Health points taken from someone whose maximum is `maxHealth`, never
    // more than the cap's share of it.
    [[nodiscard]] float Total(std::string_view key, float maxHealth, const Settings &settings) const noexcept;
    // Hours until the first of theirs heals; 0 with none.
    [[nodiscard]] double NextHeals(std::string_view key, double nowHours) const noexcept;

    [[nodiscard]] std::string ToJson() const;
    [[nodiscard]] static std::optional<Wounds> FromJson(std::string_view text);
    friend bool operator==(const Wounds &, const Wounds &) = default;

  private:
    struct Bearer
    {
        std::string key;
        std::string name;
        std::vector<Wound> wounds;
        friend bool operator==(const Bearer &, const Bearer &) = default;
    };
    [[nodiscard]] const Bearer *Find(std::string_view key) const noexcept;
    std::vector<Bearer> bearers_;
};

} // namespace fhu
