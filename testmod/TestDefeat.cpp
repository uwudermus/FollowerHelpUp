// A test mod: plays a defeat mod that speaks Follower Help Up's API
// (MODDING.md), so that it can be tried before any mod does. Never released.
// It knows nothing of Follower Help Up but the events of that page.
//
// Numpad 7: the player goes down. Numpad 8: the nearest follower does.
// Numpad 9: the next way to behave. Numpad 5: everybody up at once.
//
// The player lies in an animation, as by most defeat mods; a follower in the
// engine's bleedout with the no-recovery flag on, so that health alone does
// not raise them. Everything on the game thread.

#include "game/Log.h"

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace
{

namespace log = fhu::log;

constexpr const char *kName = "FHU Test Defeat"; // and the partner file's
constexpr float kOwnShare = 0.2f;           // of health, when they stand up by themselves

enum class Way
{
    AtOnce,
    LikeScript,
    Late,
    Silent,
    UpTooLate,
    StopsClock,
    LeavesSilently,
    Lost,
    Count
};
constexpr const char *kWays[] = {
    "1: answers at once",
    "2: answers like a script, 0.3 s",
    "3: answers late, 4 s",
    "4: never answers, stands up by itself after 25 s",
    "5: says up only when standing",
    "6: 10 s clock, stops while helped",
    "7: 10 s clock, then stands up without a word",
    "8: lost instead of raised",
};
static_assert(std::size(kWays) == static_cast<std::size_t>(Way::Count));
Way g_way = Way::AtOnce;

struct Held
{
    RE::ActorHandle actor;
    std::uint32_t id{0};
    bool player{false};
    Way way{Way::AtOnce};
    bool posed{false};
    float poseFor{0.0f}; // how long the pose has been tried
    bool engine{false};        // the player, down by a blow: the engine's own bleedout, no pose of ours
    bool controlsOff{false};
    bool madeEssential{false}; // the record's flag is ours, off again as they stand
    bool asked{false};
    bool standing{false}; // on their feet, the word still owed
    int help{0};
    float share{kOwnShare};
    float clock{0.0f};    // what is gone of its own time
    float sayAgain{5.0f}; // "down" anew
    float standIn{-1.0f};
    float wordIn{-1.0f};
};
std::vector<Held> g_held;
std::vector<std::uint32_t> g_fromSave; // down as the loaded save was made

bool g_catches{false};  // the player's essential flag is ours
bool g_wasOut{false};   // the player was in bleedout at the last frame
bool g_savingOff{false}; // the lock on saving is ours

std::atomic<unsigned> g_keys{0};

void Tell(const std::string &text)
{
    log::info("screen: {}", text);
    RE::SendHUDMessage::ShowHUDMessage(("TEST " + text).c_str(), nullptr, false);
}

void Say(const char *event, RE::Actor *actor, float number)
{
    log::info("says {} of {:08X}, {:.1f}", event, actor->GetFormID(), number);
    SKSE::ModCallbackEvent said{event, kName, number, actor};
    SKSE::GetModCallbackEventSource()->SendEvent(&said);
}

float MaxHealth(RE::Actor *actor)
{
    return actor->AsActorValueOwner()->GetPermanentActorValue(RE::ActorValue::kHealth);
}

void HealthTo(RE::Actor *actor, float share)
{
    auto *owner = actor->AsActorValueOwner();
    const float by = share * MaxHealth(actor) - owner->GetActorValue(RE::ActorValue::kHealth);
    if (by > 0.0f)
        owner->RestoreActorValue(RE::ActorValue::kHealth, by);
    else
        owner->DamageActorValue(RE::ActorValue::kHealth, -by);
}

void PlayerControls(bool on)
{
    using Flag = RE::UserEvents::USER_EVENT_FLAG;
    if (auto *map = RE::ControlMap::GetSingleton())
        for (const Flag flag : {Flag::kMovement, Flag::kFighting, Flag::kJumping, Flag::kSneaking, Flag::kActivate})
            map->ToggleControls(flag, on, false);
}

// What keeps them down and whole. Off for a save, and back on the next frame.
void Keep(const Held &held, RE::Actor *actor, bool on)
{
    using BaseFlag = RE::ACTOR_BASE_DATA::Flag;
    using Flag = RE::Actor::BOOL_FLAGS;
    auto *base = actor->GetActorBase();
    if (!base)
        return;
    if (held.player)
    {
        base->actorData.actorBaseFlags.set(on, BaseFlag::kInvulnerable);
        // No saving as they lie in the engine's bleedout: a save has them
        // without the essential flag, at next to no health.
        auto &charGen = static_cast<RE::PlayerCharacter *>(actor)->GetGameStatsData().byCharGenFlag;
        constexpr auto noSaving = RE::PlayerCharacter::ByCharGenFlag::kDisableSaving;
        if (on && held.engine && !charGen.all(noSaving))
        {
            charGen.set(noSaving);
            g_savingOff = true;
        }
        else if (!on && std::exchange(g_savingOff, false))
            charGen.reset(noSaving);
    }
    actor->GetActorRuntimeData().boolFlags.set(on, Flag::kNoBleedoutRecovery);
}

bool IsHeld(std::uint32_t id)
{
    return std::ranges::any_of(g_held, [id](const Held &h) { return h.id == id; });
}

void MakeEssential(RE::Actor *actor, bool on)
{
    if (auto *base = actor->GetActorBase())
        base->actorData.actorBaseFlags.set(on, RE::ACTOR_BASE_DATA::Flag::kEssential);
    actor->GetActorRuntimeData().boolFlags.set(on, RE::Actor::BOOL_FLAGS::kEssential);
}

// Nothing of ours is on them any more: every way out comes through here.
void LetGo(Held &held, RE::Actor *actor)
{
    Keep(held, actor, false);
    if (std::exchange(held.madeEssential, false))
        MakeEssential(actor, false);
    if (std::exchange(held.controlsOff, false))
        PlayerControls(true);
}

void PutDown(RE::Actor *actor)
{
    if (!actor || actor->IsDead() || IsHeld(actor->GetFormID()))
        return;
    Held held;
    held.actor = actor->GetHandle();
    held.id = actor->GetFormID();
    held.player = actor->IsPlayerRef();
    held.way = g_way;
    log::info("down: {:08X}, way {}", held.id, kWays[static_cast<int>(g_way)]);
    g_held.push_back(held);
    const bool clocked = held.way == Way::StopsClock || held.way == Way::LeavesSilently;
    Say("FHU_Down", actor, clocked ? 10.0f : 0.0f);
}

// After a load the player's graph refuses the pose. Asked once, they ran on the
// spot when up (played 2026-12-20, api-1); asked each frame it was not seen to
// take it, but they stood up well (api-2). So: asked each frame, for 5 s.
void Pose(Held &held, RE::Actor *actor, float seconds)
{
    const auto *state = actor->AsActorState();
    if (held.player)
    {
        if (held.poseFor == 0.0f)
        {
            held.engine = state && state->IsBleedingOut();
            HealthTo(actor, 0.05f);
            if (held.engine)
            {
                held.posed = true;
                log::info("pose: the player is in the engine's bleedout");
                return;
            }
            held.controlsOff = true;
            PlayerControls(false);
        }
        held.poseFor += (std::max)(seconds, 0.001f);
        const bool taken = actor->NotifyAnimationGraph("BleedoutStart");
        held.posed = taken || held.poseFor > 5.0f;
        if (held.posed)
            log::info("pose: the player's graph took BleedoutStart: {}, after {:.2f} s", taken, held.poseFor);
        return;
    }
    held.posed = true;
    if (state && state->IsBleedingOut())
        return;
    // The engine's own way down, for which they have to be essential. On the
    // record too: on the actor alone the engine takes it off within a frame.
    auto *base = actor->GetActorBase();
    const bool essential = !base || base->IsEssential();
    held.madeEssential = !essential;
    MakeEssential(actor, true);
    auto *owner = actor->AsActorValueOwner();
    owner->DamageActorValue(RE::ActorValue::kHealth, owner->GetActorValue(RE::ActorValue::kHealth) + 1.0f);
    log::info("pose: {:08X} was essential {}, in bleedout now {}", held.id, essential,
              state && state->IsBleedingOut());
}

void Stand(Held &held, RE::Actor *actor)
{
    held.standing = true;
    // The health before the essential flag goes: at nothing they would die.
    Keep(held, actor, false);
    HealthTo(actor, held.share);
    LetGo(held, actor);
    if (held.player && !held.engine)
    {
        const bool taken = actor->NotifyAnimationGraph("BleedoutStop");
        log::info("pose: the player's graph took BleedoutStop: {}", taken);
    }
    log::info("stands: {:08X}, health to {:.0f}%", held.id, held.share * 100.0f);
}

void Drop(std::uint32_t id)
{
    std::erase_if(g_held, [id](const Held &h) { return h.id == id; });
}

// Asked to raise them.
void OnRaise(Held &held, RE::Actor *actor, float share)
{
    if (held.asked)
        log::warn("asked a SECOND time to raise {:08X}", held.id);
    held.asked = true;
    held.share = share;
    switch (held.way)
    {
    case Way::LikeScript:
        held.standIn = 0.3f;
        break;
    case Way::Late:
        held.standIn = 4.0f;
        break;
    case Way::Silent:
        held.standIn = 25.0f;
        break;
    case Way::UpTooLate:
        Stand(held, actor);
        held.wordIn = 1.5f;
        break;
    case Way::Lost:
        Say("FHU_Lost", actor, 0.0f);
        held.standIn = 1.0f;
        break;
    default: // inside the call
    {
        const std::uint32_t id = held.id;
        Stand(held, actor);
        Say("FHU_Up", actor, 0.0f);
        Drop(id);
        break;
    }
    }
}

class Ear final : public RE::BSTEventSink<SKSE::ModCallbackEvent>
{
  public:
    RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent *event,
                                          RE::BSTEventSource<SKSE::ModCallbackEvent> *) override
    {
        const auto same = [](const RE::BSFixedString &a, const char *b) { return _stricmp(a.c_str(), b) == 0; };
        if (!event || !event->sender || !(same(event->eventName, "FHU_Help") || same(event->eventName, "FHU_Raise")) ||
            !same(event->strArg, kName))
            return RE::BSEventNotifyControl::kContinue;
        const bool raise = same(event->eventName, "FHU_Raise");
        const std::uint32_t id = event->sender->GetFormID();
        log::info("hears {} of {:08X}, {:.2f}", event->eventName.c_str(), id, event->numArg);
        const auto held = std::ranges::find(g_held, id, &Held::id);
        auto *actor = event->sender->As<RE::Actor>();
        if (held == g_held.end() || !actor)
            return RE::BSEventNotifyControl::kContinue;
        if (raise)
        {
            Tell("asked to raise");
            OnRaise(*held, actor, event->numArg);
            return RE::BSEventNotifyControl::kContinue;
        }
        held->help = static_cast<int>(event->numArg);
        Tell(held->help == 2 ? "a helper is by them" : held->help == 1 ? "a helper is on the way" : "nobody helps");
        return RE::BSEventNotifyControl::kContinue;
    }
};
Ear g_ear;

// One frame of one of them; false once it is done with them.
bool Step(Held &held, float seconds)
{
    const auto pointer = held.actor.get();
    RE::Actor *actor = pointer.get();
    if (!actor)
        return false;
    if (actor->IsDead())
    {
        log::warn("{:08X} is dead", held.id);
        LetGo(held, actor);
        return false;
    }
    if (!actor->Is3DLoaded())
        return true;
    if (!held.posed)
        Pose(held, actor, seconds);
    if (!held.standing)
    {
        Keep(held, actor, true);
        if (held.player)
            HealthTo(actor, 0.05f);
    }
    const auto due = [seconds](float &left) {
        if (left < 0.0f)
            return false;
        left -= seconds;
        return left <= 0.0f;
    };
    if (due(held.wordIn))
    {
        Say("FHU_Up", actor, 0.0f);
        return false;
    }
    if (due(held.standIn))
    {
        Stand(held, actor);
        // The silent one says nothing at all, the lost one has said it.
        if (held.way != Way::Silent && held.way != Way::Lost)
            Say("FHU_Up", actor, 0.0f);
        return false;
    }
    if (held.asked)
        return true;
    const bool clocked = held.way == Way::StopsClock || held.way == Way::LeavesSilently;
    if (!clocked)
    {
        if (due(held.sayAgain))
        {
            held.sayAgain = 5.0f;
            Say("FHU_Down", actor, 0.0f);
        }
        return true;
    }
    if (held.way == Way::LeavesSilently || held.help == 0)
        held.clock += seconds;
    if (held.clock < 10.0f)
        return true;
    Stand(held, actor);
    Tell("its clock ran out");
    if (held.way == Way::StopsClock)
        Say("FHU_Up", actor, 0.0f);
    return false;
}

RE::Actor *NearestFollower(RE::PlayerCharacter *player)
{
    RE::Actor *nearest = nullptr;
    const auto *lists = RE::ProcessLists::GetSingleton();
    if (!lists)
        return nullptr;
    const auto away = [player](RE::Actor *a) { return a->GetPosition().GetDistance(player->GetPosition()); };
    for (const RE::ActorHandle &handle : lists->highActorHandles)
        if (const auto actor = handle.get(); actor && actor->IsPlayerTeammate() && !actor->IsDead() &&
                                             actor->Is3DLoaded() && actor->HasKeywordString("ActorTypeNPC") &&
                                             !IsHeld(actor->GetFormID()) && (!nearest || away(actor.get()) < away(nearest)))
            nearest = actor.get();
    return nearest;
}

// A blow that would kill the player puts them down, as a defeat mod does: they
// are essential in memory (off for a save), so the engine's bleedout comes in
// place of the death.
void CatchDeath(RE::PlayerCharacter *player, bool on)
{
    auto *base = player->GetActorBase();
    if (!on)
    {
        if (std::exchange(g_catches, false))
            MakeEssential(player, false);
        return;
    }
    if (base && !base->actorData.actorBaseFlags.all(RE::ACTOR_BASE_DATA::Flag::kEssential))
    {
        MakeEssential(player, true);
        g_catches = true;
        log::info("a blow that would kill the player is caught from here on");
    }
    const auto *state = player->AsActorState();
    const bool out = state && state->IsBleedingOut();
    if (out && !std::exchange(g_wasOut, out))
    {
        if (!IsHeld(player->GetFormID()))
        {
            Tell("that blow would have killed you");
            PutDown(player);
        }
    }
    g_wasOut = out;
}

void Frame(RE::PlayerCharacter *player, float seconds)
{
    if (player->Is3DLoaded() && !player->IsDead())
        CatchDeath(player, true);
    const unsigned keys = g_keys.exchange(0);
    if (keys & 1u)
        PutDown(player);
    if (keys & 2u)
    {
        if (RE::Actor *follower = NearestFollower(player))
            PutDown(follower);
        else
            Tell("no follower near");
    }
    if (keys & 4u)
    {
        g_way = static_cast<Way>((static_cast<int>(g_way) + 1) % static_cast<int>(Way::Count));
        Tell(kWays[static_cast<int>(g_way)]);
    }
    if (keys & 8u)
    {
        // Taken over first: nothing of ours is on them when the word is out.
        for (Held &held : std::exchange(g_held, {}))
            if (const auto actor = held.actor.get())
            {
                Stand(held, actor.get());
                Say("FHU_Up", actor.get(), 0.0f);
            }
        Tell("everybody up");
    }
    std::erase_if(g_held, [seconds](Held &held) { return !Step(held, seconds); });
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
            switch (button->GetIDCode())
            {
            case 0x47: // Numpad 7
                g_keys |= 1u;
                break;
            case 0x48: // Numpad 8
                g_keys |= 2u;
                break;
            case 0x49: // Numpad 9
                g_keys |= 4u;
                break;
            case 0x4C: // Numpad 5
                g_keys |= 8u;
                break;
            default:
                break;
            }
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};
Keys g_keySink;

// Who is down goes into the save, so that they are put down, and said to be,
// once it is loaded: what the API asks of a mod.
constexpr std::uint32_t kRecord = 'DOWN';
void OnSave(SKSE::SerializationInterface *save)
{
    if (!save->OpenRecord(kRecord, 1))
        return;
    for (const Held &held : g_held)
        if (!held.standing)
            save->WriteRecordData(&held.id, sizeof(held.id));
}
void OnLoad(SKSE::SerializationInterface *save)
{
    std::uint32_t type = 0, version = 0, length = 0;
    while (save->GetNextRecordInfo(type, version, length))
        for (std::uint32_t read = 0; type == kRecord && read + sizeof(std::uint32_t) <= length;
             read += sizeof(std::uint32_t))
        {
            std::uint32_t id = 0;
            RE::FormID now = 0;
            if (save->ReadRecordData(&id, sizeof(id)) == sizeof(id) && save->ResolveFormID(id, now))
                g_fromSave.push_back(now);
        }
}

void OnMessage(SKSE::MessagingInterface::Message *message)
{
    switch (message->type)
    {
    case SKSE::MessagingInterface::kDataLoaded:
    {
        SKSE::GetModCallbackEventSource()->AddEventSink(&g_ear);
        if (auto *input = RE::BSInputDeviceManager::GetSingleton())
            input->AddEventSink(&g_keySink);
        REL::Relocation<std::uintptr_t> table{RE::VTABLE_PlayerCharacter[0]};
        PlayerUpdate::original = table.write_vfunc(0xAD, PlayerUpdate::Thunk);
        log::info("ready: numpad 7 the player, 8 the nearest follower, 9 the way to behave, 5 everybody up");
        break;
    }
    case SKSE::MessagingInterface::kSaveGame:
        for (const Held &held : g_held)
            if (const auto actor = held.actor.get())
                Keep(held, actor.get(), false);
        if (auto *player = RE::PlayerCharacter::GetSingleton())
            CatchDeath(player, false);
        break;
    case SKSE::MessagingInterface::kPreLoadGame:
    case SKSE::MessagingInterface::kNewGame:
        for (Held &held : std::exchange(g_held, {}))
            if (const auto actor = held.actor.get())
                LetGo(held, actor.get());
        if (auto *player = RE::PlayerCharacter::GetSingleton())
            CatchDeath(player, false);
        g_wasOut = false;
        g_fromSave.clear();
        break;
    case SKSE::MessagingInterface::kPostLoadGame:
        if (message->data)
            for (const std::uint32_t id : std::exchange(g_fromSave, {}))
            {
                log::info("the save was made with {:08X} down: down again", id);
                PutDown(RE::TESForm::LookupByID<RE::Actor>(id));
            }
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
    log::info("FHU Test Defeat (game {}): a test mod, not for release", skse->RuntimeVersion().string("."));
    if (REL::Module::IsVR())
        return true;
    const auto *save = SKSE::GetSerializationInterface();
    save->SetUniqueID('FHTD');
    save->SetSaveCallback(OnSave);
    save->SetLoadCallback(OnLoad);
    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage))
        log::error("could not register for SKSE's messages: does nothing");
    return true;
}
