#include "game/PlayerDown.h"

#include "game/Log.h"
#include "game/Tick.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <string>
#include <string_view>

namespace fhu::game
{
namespace
{

// Death Alternative has the player down (its events say so), and when it last
// said so: da_UpdateBleedout comes every second while they lie there.
std::atomic<bool> g_daymoylDown{false};
std::atomic<double> g_daymoylHeardAt{0.0};
// da_PlayerRecovered heard since the last raise asked for, or the last fall.
std::atomic<bool> g_daymoylSaidUp{false};
// Silence this long is taken as up: an end event missed would otherwise send
// followers to a standing player until the next load. The first
// da_UpdateBleedout came 3.6 s after da_BeginBleedout in play (2026-12-12).
constexpr double kDaymoylSilence = 6.0;
// When the silence was last asked about or held (below): what passes while
// nobody asks -- the game paused, or not running at all -- is no silence of
// Death Alternative's (found reading the code, 2026-12-13: a pause of over
// 6 s, this mod's own menu among them, read as "up" for the rest of that
// defeat).
std::atomic<double> g_daymoylAskedAt{0.0};

double SteadySeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::vector<DefeatMod> g_supported{
    {"Death Alternative - Your Money or Your Life", "daymoyl.esm",
     "Default settings."},
    {"Acheron / Acheron NG", "Acheron.esm",
     "In its settings, turn off \"Defeat Followers alongside Player\" and set \"Mid Combat Event Chance\" to 0%."},
    {"Shadow of Skyrim", "Shadow of Skyrim.esp",
     "In its settings, set \"Bleedout Style\" to Animation and \"Bleedout Timer\" to 20 s or more, and leave "
     "\"Allow Revive\" on."},
};

// Death Alternative's events: da_BeginBleedout is always the first of a
// defeat; the others end the stretch in which a follower could help (it stood
// the player up itself, or went on to a defeat scenario or a death).
class DaymoylEvents final : public RE::BSTEventSink<SKSE::ModCallbackEvent>
{
  public:
    RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent *event,
                                          RE::BSTEventSource<SKSE::ModCallbackEvent> *) override
    {
        const char *raw = event ? event->eventName.c_str() : nullptr;
        if (!raw)
            return RE::BSEventNotifyControl::kContinue;
        const std::string_view name = raw;
        if (name == "da_UpdateBleedout")
            g_daymoylHeardAt = SteadySeconds();
        else if (name == "da_BeginBleedout")
        {
            g_daymoylHeardAt = SteadySeconds();
            g_daymoylAskedAt = SteadySeconds();
            g_daymoylSaidUp = false;
            g_daymoylDown = true;
            log::info("player: down by Death Alternative");
            RouseTick();
        }
        else if (name == "da_PlayerRecovered")
            g_daymoylSaidUp = true;
        else if (name == "da_EndBleedout" || name == "da_BeginBlackout" || name == "da_BeginDying" ||
                 name == "da_BeginDrowning")
        {
            if (g_daymoylDown.exchange(false))
                log::info("player: no longer down by Death Alternative ({})", name);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};
DaymoylEvents g_daymoylEvents;

} // namespace

void InstallPlayerDown()
{
    if (auto *source = SKSE::GetModCallbackEventSource())
        source->AddEventSink(&g_daymoylEvents);
    std::string found;
    if (auto *data = RE::TESDataHandler::GetSingleton())
        for (DefeatMod &mod : g_supported)
            if ((mod.loaded = data->LookupModByName(mod.plugin) != nullptr))
                found += fmt::format("{}{}", found.empty() ? "" : ", ", mod.plugin);
    log::info("player: followers help the player up when a death-alternative mod puts them down; supported and "
              "loaded: {}",
              found.empty() ? "none" : found);
}

const std::vector<DefeatMod> &SupportedDefeatMods() noexcept
{
    return g_supported;
}

bool AnyDefeatModLoaded() noexcept
{
    return std::ranges::any_of(g_supported, &DefeatMod::loaded);
}

void ForgetPlayerDown()
{
    g_daymoylDown = false;
}

void HoldPlayerDownClock()
{
    if (!g_daymoylDown.load())
        return;
    const double now = SteadySeconds();
    const double asked = g_daymoylAskedAt.exchange(now);
    g_daymoylHeardAt = g_daymoylHeardAt.load() + (std::max)(0.0, now - asked);
}

bool PlayerDown()
{
    if (!g_daymoylDown.load())
        return false;
    // Asked every look while the game runs; a gap longer than that and the
    // game stood still, with its scripts.
    const double now = SteadySeconds();
    if (const double asked = g_daymoylAskedAt.exchange(now); now - asked > 1.0)
        g_daymoylHeardAt = g_daymoylHeardAt.load() + (now - asked);
    if (now - g_daymoylHeardAt.load() <= kDaymoylSilence)
        return true;
    if (g_daymoylDown.exchange(false))
        log::info("player: no word from Death Alternative for {:.0f} s -- taken as up", kDaymoylSilence);
    return false;
}

RE::TESQuest *ShadowOfSkyrimQuest()
{
    static RE::TESQuest *const quest = [] {
        auto *data = RE::TESDataHandler::GetSingleton();
        return data ? data->LookupForm<RE::TESQuest>(0x80A, "Shadow of Skyrim.esp") : nullptr; // _ShadowOfSkyrimQuest
    }();
    return quest;
}

bool ShadowOfSkyrimRunning()
{
    const auto *quest = ShadowOfSkyrimQuest();
    return quest && quest->IsRunning();
}

bool ShadowOfSkyrimLoaded()
{
    return ShadowOfSkyrimQuest() != nullptr;
}

std::string ShadowOfSkyrimQuestState()
{
    const auto *quest = ShadowOfSkyrimQuest();
    if (!quest)
        return {};
    return fmt::format("Shadow of Skyrim's quest: enabled {}, running (as asked) {}, stopped {}, flags {:#x}",
                       quest->IsEnabled(), quest->IsRunning(), quest->IsStopped(), quest->data.flags.underlying());
}

bool ShadowOfSkyrimHolds()
{
    // Seen in play 2026-12-12: right after the bleedout event it is no longer
    // the engine's bleedout. What holds is its own: health kept at or below
    // nothing, regeneration off, until its window ends or health comes back.
    auto *player = RE::PlayerCharacter::GetSingleton();
    auto *owner = player ? player->AsActorValueOwner() : nullptr;
    // Its blackout and respawn teleport keep health low too: never across a load.
    auto *ui = RE::UI::GetSingleton();
    if (!owner || player->IsDead() || !player->Is3DLoaded() || (ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME)))
        return false;
    return ShadowOfSkyrimRunning() && owner->GetActorValue(RE::ActorValue::kHealth) <= 0.0f;
}

bool RaisePlayer(float healthShare)
{
    if (!g_daymoylDown.load())
        return false;
    auto *player = RE::PlayerCharacter::GetSingleton();
    auto *owner = player ? player->AsActorValueOwner() : nullptr;
    // Added to the few points it stands the player up with itself.
    const float health = owner ? healthShare * owner->GetPermanentActorValue(RE::ActorValue::kHealth) : 0.0f;
    g_daymoylSaidUp = false;
    SKSE::ModCallbackEvent event{"da_StartRecoverSequence", "", health, nullptr};
    SKSE::GetModCallbackEventSource()->SendEvent(&event);
    return true;
}

bool DeathAlternativeSaidUp() noexcept
{
    return g_daymoylSaidUp.load();
}

} // namespace fhu::game
