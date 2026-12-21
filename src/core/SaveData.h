#pragma once
// What the mod keeps in the SKSE co-save, and what a loaded save's records
// mean. The game side talks to SKSE (game/Save.cpp); the framing and the
// reading are here, where they can be tested without a save. No Skyrim.
//
// SKSE gives each plugin a block of its own in the co-save, found by four
// letters; in it the plugin writes records, each with four letters of its
// own, a version and bytes. Ours holds one record: the run distances the
// player set, as JSON text (core/Distances.h). With none set there is no
// record at all.

#include "core/Distances.h"
#include "core/Falls.h"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fhu
{

// Four letters as the number SKSE files a block or a record under: the
// first letter in the highest byte.
[[nodiscard]] consteval std::uint32_t FourCC(const char (&letters)[5]) noexcept
{
    std::uint32_t number = 0;
    for (int i = 0; i < 4; ++i)
        number = (number << 8) | static_cast<unsigned char>(letters[i]);
    return number;
}

// Our block. Never to change: a save made under other letters is a save
// with no distances.
inline constexpr std::uint32_t kSaveBlock = FourCC("FHUP");
// The run distances, and the version of how they are written. A record of a
// later version is not read and not lost: it is written back as it came. A
// new field an older build may ignore needs no new version; one it must not
// ignore does.
inline constexpr std::uint32_t kRunDistancesTag = FourCC("DIST");
inline constexpr std::uint32_t kRunDistancesVersion = 1;
// The wounds of the followers (core/Falls.h). The original Follower Help Up
// does not know the letters and carries the record untouched.
inline constexpr std::uint32_t kWoundsTag = FourCC("WOND");
inline constexpr std::uint32_t kWoundsVersion = 1;

// The most a record of ours may be. It is a few hundred bytes of JSON; one
// in the megabytes is not ours to read.
inline constexpr std::uint32_t kMaxRecordBytes = 1u << 20;

// The most of a record that is taken off the save at all, to be carried: a
// record bigger than ours may be, or cut short, is not ours to read, but it
// is somebody's -- a later build's, perhaps -- and is written back as far as
// it came. Past this it is a damaged save, and nothing is allocated for it.
inline constexpr std::uint32_t kMaxCarriedBytes = 16u << 20;
[[nodiscard]] constexpr bool CarriesRecord(std::uint32_t length) noexcept
{
    return length <= kMaxCarriedBytes;
}

// One record, as it comes off a save and as it goes back into one.
struct SaveRecord
{
    std::uint32_t tag{0};
    std::uint32_t version{0};
    std::string bytes;

    friend bool operator==(const SaveRecord &, const SaveRecord &) = default;
};

// What a save's records hold. Of two records of ours the later wins whole.
// Every record this build cannot read -- a newer version, letters it does
// not know, JSON that does not parse, a record of ours bigger than ours may
// be or cut short -- is carried, to be written back as it came, and said in
// a warning.
struct LoadedSave
{
    Distances distances;
    Wounds wounds;
    std::vector<SaveRecord> carried;
    std::vector<std::string> warnings;
};
[[nodiscard]] LoadedSave ReadSave(std::span<const SaveRecord> records);

// The records a save is written from: the distances as they are now, if
// there are any, then what was carried, as it came.
[[nodiscard]] std::vector<SaveRecord> WriteSave(const Distances &distances, std::span<const SaveRecord> carried,
                                                const Wounds &wounds = {});

} // namespace fhu
