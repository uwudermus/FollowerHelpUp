#include "game/Save.h"

#include "core/SaveData.h"
#include "game/CombatArea.h"
#include "game/Falls.h"
#include "game/PlayerFall.h"
#include "game/HelpUp.h"
#include "game/Log.h"
#include "game/Partners.h"
#include "game/State.h"
#include "game/Tick.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace fhu::game
{

namespace
{

// One record into the save being written.
[[nodiscard]] bool Put(const SKSE::SerializationInterface &save, const SaveRecord &record)
{
    if (record.bytes.empty())
        return save.OpenRecord(record.tag, record.version);
    return save.WriteRecord(record.tag, record.version, record.bytes.data(),
                            static_cast<std::uint32_t>(record.bytes.size()));
}

// Every record of our block off the save being loaded, whole where it can
// be. What they mean is not asked here.
[[nodiscard]] std::vector<SaveRecord> TakeAll(const SKSE::SerializationInterface &save)
{
    std::vector<SaveRecord> records;
    SaveRecord next;
    std::uint32_t size = 0;
    while (save.GetNextRecordInfo(next.tag, next.version, size))
    {
        // Too big to be anybody's: a damaged save, and nothing is allocated
        // for it.
        if (!CarriesRecord(size))
        {
            log::error("save: record {:08X} claims {} bytes -- a damaged save; skipped", next.tag, size);
            continue;
        }
        next.bytes.assign(size, '\0');
        if (size != 0)
        {
            // Cut short: what there is of it is kept, to be written back.
            const std::uint32_t got = save.ReadRecordData(next.bytes.data(), size);
            if (got < size)
            {
                log::warn("save: record {:08X} is cut short ({} of {} bytes) -- kept as far as it came", next.tag, got,
                          size);
                next.bytes.resize(got);
            }
        }
        records.push_back(next);
    }
    return records;
}

// The game is saving.
void WriteOurBlock(SKSE::SerializationInterface *save)
{
    const auto lock = LockState();
    const std::vector<SaveRecord> records = WriteSave(CurrentDistances(), CarriedRecords(), CurrentWounds());
    const auto lost = std::ranges::count_if(records, [save](const SaveRecord &record) { return !Put(*save, record); });
    if (lost != 0)
        log::error("save: {} record(s) could not be written", lost);
    log::info("save: wrote run distances for {} follower(s), {} carried", CurrentDistances().Entries().size(),
              CarriedRecords().size());
}

// A save is being loaded, and our block was found in it.
void ReadOurBlock(SKSE::SerializationInterface *save)
{
    LoadedSave loaded = ReadSave(TakeAll(*save));

    const auto lock = LockState();
    for (const std::string &warning : loaded.warnings)
        log::warn("save: {}", warning);
    CurrentDistances() = std::move(loaded.distances);
    CarriedRecords() = std::move(loaded.carried);
    CurrentWounds() = std::move(loaded.wounds);
    log::info("save: run distances for {} follower(s), {} carried", CurrentDistances().Entries().size(),
              CarriedRecords().size());
}

// The game being played is left behind -- for a save about to be loaded, or
// for a new game: nothing known of it holds any more. SKSE calls this first,
// then (for a load) ReadOurBlock, then tells the plugin the load is done. No
// actor is touched here, they are on their way out; the areas were seen to
// before the load began (plugin.cpp).
void LeaveGame(SKSE::SerializationInterface *)
{
    const auto lock = LockState();
    ResetState();
    ForgetAreas();
    ForgetPartners();
    ResetHelpUps();
    ResetFalls();
    ResetPlayerFall();
    ResetTick();
}

} // namespace

void RegisterSaveData()
{
    const auto *skse = SKSE::GetSerializationInterface();
    if (!skse)
    {
        log::error("save: no SKSE serialization interface -- run distances will not be kept in saves");
        return;
    }
    skse->SetUniqueID(kSaveBlock);
    skse->SetSaveCallback(WriteOurBlock);
    skse->SetLoadCallback(ReadOurBlock);
    skse->SetRevertCallback(LeaveGame);
}

} // namespace fhu::game
