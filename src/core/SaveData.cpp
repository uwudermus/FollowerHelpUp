#include "core/SaveData.h"

#include <format>
#include <optional>
#include <utility>

namespace fhu
{

LoadedSave ReadSave(std::span<const SaveRecord> records)
{
    LoadedSave loaded;
    for (const SaveRecord &record : records)
    {
        if (record.tag == kWoundsTag && record.version == kWoundsVersion && record.bytes.size() <= kMaxRecordBytes)
            if (auto wounds = Wounds::FromJson(record.bytes))
            {
                loaded.wounds = std::move(*wounds);
                continue;
            }
        if (record.tag != kRunDistancesTag)
        {
            loaded.warnings.push_back(std::format("record {:08X} has letters this build does not know -- kept as it is",
                                                  record.tag));
            loaded.carried.push_back(record);
            continue;
        }
        if (record.version != kRunDistancesVersion)
        {
            loaded.warnings.push_back(std::format(
                "the run distances are of version {}, this build reads {} -- kept as they are, and the ini's used",
                record.version, kRunDistancesVersion));
            loaded.carried.push_back(record);
            continue;
        }
        if (record.bytes.size() > kMaxRecordBytes)
        {
            loaded.warnings.push_back(std::format(
                "the run distances are {} bytes, more than a record of ours may be -- kept as they are, and the ini's used",
                record.bytes.size()));
            loaded.carried.push_back(record);
            continue;
        }
        std::optional<Distances> read = DistancesFromJson(record.bytes);
        if (!read)
        {
            loaded.warnings.push_back("the run distances could not be read -- kept as they are, and the ini's used");
            loaded.carried.push_back(record);
            continue;
        }
        // Of two records of ours the later wins whole.
        loaded.distances = std::move(*read);
    }
    return loaded;
}

std::vector<SaveRecord> WriteSave(const Distances &distances, std::span<const SaveRecord> carried,
                                  const Wounds &wounds)
{
    std::vector<SaveRecord> records;
    records.reserve(carried.size() + 1);
    if (!distances.Entries().empty() || !distances.helpPlayer || !distances.playerHelps || !distances.ownFall ||
        distances.glow)
        records.push_back({kRunDistancesTag, kRunDistancesVersion, DistancesToJson(distances)});
    if (!wounds.Empty())
        records.push_back({kWoundsTag, kWoundsVersion, wounds.ToJson()});
    records.insert(records.end(), carried.begin(), carried.end());
    return records;
}

} // namespace fhu
