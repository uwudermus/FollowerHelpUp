// A test mod: plays a mod of consequences that speaks Follower Help Up's API,
// case B (MODDING.md, "Consequences"), so that it can be tried before any mod
// does. Never released. It knows nothing of Follower Help Up but the events of
// that page, and its file in Takers (no Partners file: Fall instead of dying
// stays on).
//
// It shows every FHU_Fell, FHU_Rose and FHU_Defeat on the screen.
// Numpad 4: takes the fall of the nearest follower lying in bleedout.
// Numpad 6: what is done with a fall taken -- stand up after 5 s, or kill --
//           and whether the player's lost fall is taken at all.
// Everything on the game thread.

#include "game/Log.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

namespace
{

namespace log = fhu::log;

constexpr const char *kName = "FHU Test Taker"; // and the taker file's

enum class Way
{
    StandUp,
    Kill,
    NoAnswer, // the player's lost fall is not taken; a follower's is stood up
    Count
};
constexpr const char *kWays[] = {
    "1: take, stand up after 5 s",
    "2: take, kill after 2 s",
    "3: do not take the player's fall (a follower's: stand up)",
};
static_assert(std::size(kWays) == static_cast<std::size_t>(Way::Count));
Way g_way = Way::StandUp;

struct Taken
{
    RE::ActorHandle actor;
    std::uint32_t id{0};
    bool kill{false};
    float waitTake{0.0f}; // the player's: a moment before the answer, as a script would
    bool said{false};
    float left{0.0f};
};
std::vector<Taken> g_taken; // game thread

std::atomic<unsigned> g_keys{0};

// A defeat heard on the dispatcher's thread, done on the next frame.
std::atomic<bool> g_defeatHeard{false};
std::atomic<float> g_defeatSeconds{0.0f};

void Tell(const std::string &text)
{
    log::info("screen: {}", text);
    RE::SendHUDMessage::ShowHUDMessage(("TAKER " + text).c_str(), nullptr, false);
}

std::string Name(RE::Actor *actor)
{
    const char *name = actor ? actor->GetDisplayFullName() : nullptr;
    return name && *name ? name : fmt::format("{:08X}", actor ? actor->GetFormID() : 0u);
}

void SayTake(RE::Actor *actor)
{
    log::info("says FHU_Take of {:08X}", actor->GetFormID());
    SKSE::ModCallbackEvent said{"FHU_Take", kName, 0.0f, actor};
    if (auto *source = SKSE::GetModCallbackEventSource())
        source->SendEvent(&said);
}

bool BleedingOut(RE::Actor *actor)
{
    const auto *state = actor ? actor->AsActorState() : nullptr;
    return state && state->IsBleedingOut() && !actor->IsDead();
}

RE::Actor *NearestFallenFollower(RE::PlayerCharacter *player)
{
    RE::Actor *nearest = nullptr;
    const auto *lists = RE::ProcessLists::GetSingleton();
    if (!lists)
        return nullptr;
    const auto away = [player](RE::Actor *a) { return a->GetPosition().GetDistance(player->GetPosition()); };
    for (const RE::ActorHandle &handle : lists->highActorHandles)
        if (const auto actor = handle.get(); actor && actor->IsPlayerTeammate() && actor->Is3DLoaded() &&
                                             BleedingOut(actor.get()) && (!nearest || away(actor.get()) < away(nearest)))
            nearest = actor.get();
    return nearest;
}

// Kill one whom the game keeps alive: their record's flags off in memory,
// as a mod that kills followers must see to itself.
void Kill(RE::Actor *actor)
{
    if (auto *base = actor->GetActorBase())
    {
        base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kEssential);
        base->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kProtected);
    }
    actor->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kEssential);
    actor->KillImpl(nullptr, 0.0f, true, true);
    Tell(fmt::format("killed {}", Name(actor)));
}

// Up: the hold off and health given; the engine stands them up.
void StandUp(RE::Actor *actor)
{
    actor->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
    auto *owner = actor->AsActorValueOwner();
    const float max = owner->GetPermanentActorValue(RE::ActorValue::kHealth);
    const float now = owner->GetActorValue(RE::ActorValue::kHealth);
    if (now < 0.5f * max)
        owner->RestoreActorValue(RE::ActorValue::kHealth, 0.5f * max - now);
    Tell(fmt::format("stood {} up", Name(actor)));
}

void TakeFollower(RE::PlayerCharacter *player)
{
    RE::Actor *follower = NearestFallenFollower(player);
    if (!follower)
    {
        Tell("no follower lies in bleedout near");
        return;
    }
    if (std::ranges::find(g_taken, follower->GetFormID(), &Taken::id) != g_taken.end())
    {
        Tell(fmt::format("{} is taken already", Name(follower)));
        return;
    }
    const bool kill = g_way == Way::Kill;
    Tell(fmt::format("takes {}: {}", Name(follower), kill ? "kills in 2 s" : "stands up in 5 s"));
    SayTake(follower);
    g_taken.push_back({follower->GetHandle(), follower->GetFormID(), kill, 0.0f, true, kill ? 2.0f : 5.0f});
}

void TakePlayer(RE::PlayerCharacter *player, float seconds)
{
    if (seconds <= 0.0f)
    {
        Tell("the player's fall is lost and nobody may take it");
        return;
    }
    if (g_way == Way::NoAnswer)
    {
        Tell(fmt::format("does not take the player's fall: they should die in {:.0f} s", seconds));
        return;
    }
    const bool kill = g_way == Way::Kill;
    Tell(fmt::format("will take the player's fall in 1 s: {}", kill ? "kills in 2 s" : "stands up in 5 s"));
    g_taken.push_back({player->GetHandle(), player->GetFormID(), kill, 1.0f, false, kill ? 2.0f : 5.0f});
}

// One frame of one taken; false once done with them.
bool Step(Taken &taken, float seconds)
{
    const auto pointer = taken.actor.get();
    RE::Actor *actor = pointer.get();
    if (!actor || actor->IsDead())
        return false;
    if (!taken.said)
    {
        taken.waitTake -= seconds;
        if (taken.waitTake > 0.0f)
            return true;
        SayTake(actor);
        taken.said = true;
        return true;
    }
    taken.left -= seconds;
    if (taken.left > 0.0f)
        return true;
    if (taken.kill)
        Kill(actor);
    else
        StandUp(actor);
    return false;
}

class Ear final : public RE::BSTEventSink<SKSE::ModCallbackEvent>
{
  public:
    RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent *event,
                                          RE::BSTEventSource<SKSE::ModCallbackEvent> *) override
    {
        if (!event || !event->sender)
            return RE::BSEventNotifyControl::kContinue;
        const char *name = event->eventName.c_str();
        const auto is = [name](const char *b) { return name && _stricmp(name, b) == 0; };
        auto *actor = event->sender->As<RE::Actor>();
        if (is("FHU_Fell"))
            Tell(fmt::format("heard: {} fell", Name(actor)));
        else if (is("FHU_Rose"))
            Tell(fmt::format("heard: {} rose ({}, down {:.1f} s)", Name(actor), event->strArg.c_str(), event->numArg));
        else if (is("FHU_Defeat"))
        {
            Tell(fmt::format("heard: {}'s fall is lost ({:.0f} s to take it)", Name(actor), event->numArg));
            if (actor && actor->IsPlayerRef())
            {
                g_defeatSeconds = event->numArg;
                g_defeatHeard = true;
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};
Ear g_ear;

void Frame(RE::PlayerCharacter *player, float seconds)
{
    const unsigned keys = g_keys.exchange(0);
    if (keys & 1u)
        TakeFollower(player);
    if (keys & 2u)
    {
        g_way = static_cast<Way>((static_cast<int>(g_way) + 1) % static_cast<int>(Way::Count));
        Tell(kWays[static_cast<int>(g_way)]);
    }
    if (g_defeatHeard.exchange(false))
        TakePlayer(player, g_defeatSeconds.load());
    std::erase_if(g_taken, [seconds](Taken &taken) { return !Step(taken, seconds); });
}

struct PlayerUpdate
{
    static void Thunk(RE::PlayerCharacter *player, float delta)
    {
        original(player, delta);
        Frame(player, delta);
    }
    static inline REL::Relocation<decltype(Thunk)> original;
};

class Keys final : public RE::BSTEventSink<RE::InputEvent *>
{
  public:
    RE::BSEventNotifyControl ProcessEvent(RE::InputEvent *const *events, RE::BSTEventSource<RE::InputEvent *> *) override
    {
        auto *ui = RE::UI::GetSingleton();
        if (!ui || ui->GameIsPaused() || ui->IsMenuOpen(RE::Console::MENU_NAME))
            return RE::BSEventNotifyControl::kContinue;
        for (auto *event = events ? *events : nullptr; event; event = event->next)
        {
            const auto *button = event->AsButtonEvent();
            if (!button || !button->IsDown() || button->GetDevice() != RE::INPUT_DEVICE::kKeyboard)
                continue;
            if (button->GetIDCode() == 0x4B) // Numpad 4
                g_keys |= 1u;
            else if (button->GetIDCode() == 0x4D) // Numpad 6
                g_keys |= 2u;
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};
Keys g_keySink;

void OnMessage(SKSE::MessagingInterface::Message *message)
{
    switch (message->type)
    {
    case SKSE::MessagingInterface::kDataLoaded:
    {
        if (auto *source = SKSE::GetModCallbackEventSource())
            source->AddEventSink(&g_ear);
        if (auto *input = RE::BSInputDeviceManager::GetSingleton())
            input->AddEventSink(&g_keySink);
        REL::Relocation<std::uintptr_t> table{RE::VTABLE_PlayerCharacter[0]};
        PlayerUpdate::original = table.write_vfunc(0xAD, PlayerUpdate::Thunk);
        log::info("ready: numpad 4 takes the nearest fallen follower, 6 the way ({})", kWays[0]);
        break;
    }
    case SKSE::MessagingInterface::kPreLoadGame:
    case SKSE::MessagingInterface::kNewGame:
        g_taken.clear();
        g_defeatHeard = false;
        break;
    default:
        break;
    }
}

} // namespace

SKSEPluginLoad(const SKSE::LoadInterface *skse)
{
    log::Init();
    SKSE::Init(skse, {.log = false});
    log::info("FHU Test Taker (game {}): a test mod, not for release", skse->RuntimeVersion().string("."));
    if (REL::Module::IsVR())
        return true;
    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage))
        log::error("could not register for SKSE's messages: does nothing");
    return true;
}
