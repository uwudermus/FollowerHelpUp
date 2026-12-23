#pragma once
// How far each follower runs to help. The ini has one distance for everyone
// (core/Settings.h); the menu's page gives a follower one of their own, and
// only those are kept here and written into the save. A follower the page
// never touched follows the ini, so a number changed there reaches them at
// once. No Skyrim.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fhu
{

struct FollowerDistance
{
    std::string key;  // "Skyrim.esm-A2C94" (core/FollowerKey.h)
    std::string name; // for a human reading the save's record
    float runDistance{0.0f};

    friend bool operator==(const FollowerDistance &, const FollowerDistance &) = default;
};

class Distances
{
  public:
    // The player's own value for this follower, else `iniDefault`.
    [[nodiscard]] float For(std::string_view key, float iniDefault) const;
    [[nodiscard]] bool Has(std::string_view key) const;
    // Held to what the slider offers, 0 to 3072. Zero is a choice like any
    // other: this follower never helps.
    void Set(std::string_view key, std::string_view name, float runDistance);
    void Clear();
    // Sorted by key, each key once.
    [[nodiscard]] const std::vector<FollowerDistance> &Entries() const noexcept
    {
        return entries_;
    }

    friend bool operator==(const Distances &, const Distances &) = default;

    // Whether followers help the player up when a death-alternative mod puts
    // them down (game/PlayerDown.h). The menu's switch; saved with the distances.
    bool helpPlayer{true};
    // Whether the player helps a downed follower up by standing by them, as a
    // follower does. The menu's switch; saved with the distances.
    bool playerHelps{true};
    // Whether the player falls into the engine's bleedout themselves when no
    // death-alternative mod is there to (core/OwnFall.h). On unless switched
    // off (off by default until 0.5.0).
    bool ownFall{true};
    // Whether helper and fallen glow gold while a help up holds (game/Glow.h).
    // The menu's switch; off unless switched on (on by default until 0.6.0).
    bool glow{false};

  private:
    std::vector<FollowerDistance> entries_;
};

// Who the menu's page lists: the followers near the player, within this many
// game units (one cell of the open world, about 58 m). A follower told to
// wait down the road is still in the loaded world, and is not with the
// player; their distance, if one was set, is kept all the same.
inline constexpr float kNearPlayerUnits = 4096.0f;
[[nodiscard]] bool IsNearPlayer(float distance) noexcept;

// The menu's slider: 49 stops, 64 units apart, from 0 (off) to 3072.
inline constexpr float kRunDistanceStep = 64.0f;
inline constexpr int kRunDistanceSteps = 48;
// The stop nearest to a distance; a distance above nothing is never stop 0,
// which reads as off.
[[nodiscard]] int RunDistanceStep(float units);
[[nodiscard]] float RunDistanceAtStep(int step);
// How a distance reads in the log: "Off" at nothing, else "1536 (22 m)" --
// game units, and metres at 0.0143 m to the unit.
[[nodiscard]] std::string RunDistanceLabel(float units);
// How it reads on the page: "Off", else "22 m".
[[nodiscard]] std::string RunDistanceMetres(float units);

// {"followers":[{"key":"Skyrim.esm-A2C94","name":"Lydia","runDistance":600}]}
[[nodiscard]] std::string DistancesToJson(const Distances &distances);
// None: text that is not ours to read (not JSON, not an object, a list that
// is not one). An entry that makes no sense -- no key, a distance that is not
// a number -- is skipped and the rest kept. Never throws.
[[nodiscard]] std::optional<Distances> DistancesFromJson(std::string_view json);

} // namespace fhu
