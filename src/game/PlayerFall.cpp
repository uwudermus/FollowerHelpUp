#include "game/PlayerFall.h"

#include "core/Falls.h"
#include "game/Falls.h"
#include "game/HelpKey.h"
#include "game/HelpUpRing.h"
#include "game/Log.h"
#include "game/PlayerDown.h"
#include "game/Settings.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <random>

namespace fhu::game
{

namespace
{

enum class Stage : std::uint8_t
{
    Up,
    Down,     // gold or red, by g_clock
    Letting,  // the killing blow goes through now
};

std::atomic<Stage> g_stage{Stage::Up};
std::atomic<bool> g_red{false};
std::mutex g_lock; // g_clock, g_self, g_limp
FallClock g_clock;
double g_lookedAt = 0.0;
float g_self = 0.0f; // the self-revive, 0 to 1
bool g_limp = false;
bool g_counted = false; // the wound of this fall given
double g_upUntil = 0.0;  // a moment safe after standing, by the steady clock
float g_sinceIdle = 0.0f;

double Steady()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

RE::TESIdleForm *Idle(const char *name)
{
    return RE::TESForm::LookupByEditorID<RE::TESIdleForm>(name);
}

void PlayIdle(RE::PlayerCharacter *player, const char *name)
{
    auto *process = player->GetActorRuntimeData().currentProcess;
    if (auto *idle = Idle(name); process && idle)
        process->PlayIdle(player, idle, player);
}

bool OnFeet(RE::PlayerCharacter *player)
{
    bool bleeding = false;
    return !player->GetGraphVariableBool("IsBleedingOut", bleeding) || !bleeding;
}

void SetLimp(RE::PlayerCharacter *player, bool on)
{
    auto *owner = player->AsActorValueOwner();
    if (!owner || on == g_limp)
        return;
    g_limp = on;
    owner->SetActorValue(RE::ActorValue::kParalysis, on ? 1.0f : 0.0f);
    if (on)
        if (auto *process = player->GetActorRuntimeData().currentProcess)
            process->KnockExplosion(player, player->GetPosition(), 0.1f);
}

void SetHealth(RE::PlayerCharacter *player, float share)
{
    auto *owner = player->AsActorValueOwner();
    if (!owner)
        return;
    const float full = player->GetActorValueMax(RE::ActorValue::kHealth);
    const float now = owner->GetActorValue(RE::ActorValue::kHealth);
    const float want = (std::max)(1.0f, full * std::clamp(share, 0.01f, 1.0f));
    if (want > now)
        owner->RestoreActorValue(RE::ActorValue::kHealth, want - now);
    else
        owner->DamageActorValue(RE::ActorValue::kHealth, now - want);
}

void TurnRed(RE::PlayerCharacter *player, const char *why)
{
    g_red = true;
    g_clock = BeginFall(FallStage::Red, CurrentSettings());
    g_self = 0.0f;
    log::info("player fall: RED -- {}", why);
    RE::SendHUDMessage::ShowHUDMessage("Has quedado inconsciente");
    if (CurrentSettings().ragdoll)
        SetLimp(player, true);
}

void GoDown(RE::PlayerCharacter *player)
{
    const Settings &settings = CurrentSettings();
    std::lock_guard lock(g_lock);
    const int wounds = CurrentWounds().Count("player");
    static std::mt19937 engine{std::random_device{}()};
    const float roll = std::uniform_real_distribution<float>(0.0f, 100.0f)(engine);
    g_stage = Stage::Down;
    g_red = false;
    g_clock = BeginFall(FallStage::Gold, settings);
    g_lookedAt = 0.0;
    g_self = 0.0f;
    g_sinceIdle = 0.0f;
    g_counted = false;
    SetHealth(player, settings.downHealthPercent / 100.0f);
    PlayIdle(player, "BleedoutStart");
    log::info("player fall: down, gold ({} wound(s): {:.0f}% to be red, rolled {:.0f})", wounds,
              FaintChance(wounds, settings), roll);
    if (Faints(wounds, roll, settings))
        TurnRed(player, "fainted at the fall");
    ShowHelpUpRing(player);
}

void Stand(RE::PlayerCharacter *player, float share, const char *why)
{
    std::lock_guard lock(g_lock);
    SetLimp(player, false);
    g_stage = Stage::Up;
    g_red = false;
    g_self = 0.0f;
    SetHealth(player, share);
    // Stood by a helper's animation already: nothing more to play.
    if (!OnFeet(player) && !InHelpersAnimation(player->GetFormID()))
        PlayIdle(player, "BleedoutStop");
    g_upUntil = Steady() + 3.0;
    WantHelpKey(false);
    FinishHelpUpRing(player->GetFormID());
    log::info("player fall: up -- {}", why);
}

// The killing blow goes through: a death, or whatever a mod makes of one.
void LetGo(RE::PlayerCharacter *player, const char *why)
{
    {
        std::lock_guard lock(g_lock);
        SetLimp(player, false);
        g_stage = Stage::Letting;
        g_red = false;
    }
    WantHelpKey(false);
    UndressHelpUpRing(player->GetFormID());
    log::info("player fall: let go -- {}{}", why, ShadowOfSkyrimRunning() ? "; Shadow of Skyrim has it" : "");
    if (auto *owner = player->AsActorValueOwner())
        owner->DamageActorValue(RE::ActorValue::kHealth, owner->GetActorValue(RE::ActorValue::kHealth) + 50.0f);
    g_stage = Stage::Up;
}

bool On()
{
    const Settings &s = CurrentSettings();
    return s.enabled && s.downStages && s.playerFall && !OtherPlayerFall();
}

// PlayerCharacter's HandleHealthDamage (slot 0x104 of its first vtable, SE and AE).
struct Damage
{
    static void Thunk(RE::Actor *target, RE::Actor *attacker, float amount)
    {
        auto *player = RE::PlayerCharacter::GetSingleton();
        if (target != player || !On() || g_stage == Stage::Letting)
            return original(target, attacker, amount);
        if (g_stage == Stage::Up && Steady() < g_upUntil)
            return; // a moment to get up
        auto *owner = player->AsActorValueOwner();
        const float health = owner ? owner->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
        if (g_stage == Stage::Down)
        {
            if (g_red)
                return; // unconscious: nothing more to take
            if (amount >= health)
            {
                std::lock_guard lock(g_lock);
                owner->RestoreActorValue(RE::ActorValue::kHealth, 1.0f - health);
                TurnRed(player, "struck down again");
                return;
            }
            return original(target, attacker, amount);
        }
        // On their feet: a blow that would kill puts them on their knees.
        if (amount >= health && !player->IsInKillMove())
        {
            GoDown(player);
            return;
        }
        original(target, attacker, amount);
    }
    static inline REL::Relocation<decltype(Thunk)> original;
};

} // namespace

void InstallPlayerFall()
{
    REL::Relocation<std::uintptr_t> table{RE::VTABLE_PlayerCharacter[0]};
    Damage::original = table.write_vfunc(0x104, Damage::Thunk);
    log::info("player fall: damage hook in{}", OtherPlayerFall() ? " -- but Player Self Revive is loaded, ours stays off" : "");
}

bool OtherPlayerFall()
{
    static const bool loaded = REX::W32::GetModuleHandleW(L"PlayerSelfRevive.dll") != nullptr ||
                               REX::W32::GetModuleHandleW(L"SkyrimDBNO.dll") != nullptr;
    return loaded;
}

bool PlayerDownByUs()
{
    return g_stage == Stage::Down;
}

bool PlayerUnconscious()
{
    return g_stage == Stage::Down && g_red;
}

bool StandPlayerUp(float healthShare)
{
    if (!PlayerDownByUs())
        return false;
    auto *player = RE::PlayerCharacter::GetSingleton();
    if (!player)
        return false;
    Stand(player, healthShare, "helped up");
    return true;
}

void StepPlayerFall(double now, const std::vector<RE::Actor *> &followers, bool helped)
{
    auto *player = RE::PlayerCharacter::GetSingleton();
    if (!player || g_stage != Stage::Down)
        return;
    if (!On())
    {
        Stand(player, 0.3f, "the fall was switched off");
        return;
    }
    const Settings &settings = CurrentSettings();
    // Nobody left on their feet to come: straight to what follows a death.
    const bool someone = std::ranges::any_of(followers, [](RE::Actor *a) {
        return a && !a->IsDead() && !(a->AsActorState() && a->AsActorState()->IsBleedingOut()) && !Unconscious(a->GetFormID());
    });
    std::unique_lock lock(g_lock);
    if (!g_counted)
    {
        g_counted = true;
        CurrentWounds().Add("player", "player", GameHours(), settings);
    }
    const double seconds = g_lookedAt > 0.0 ? (std::max)(0.0, now - g_lookedAt) : 0.0;
    g_lookedAt = now;
    const bool selfHelping = !g_red && g_self > 0.0f && HelpKeyHeld();
    if (g_red && !someone)
    {
        lock.unlock();
        LetGo(player, "unconscious and nobody left to help");
        return;
    }
    switch (StepFall(g_clock, seconds, helped || selfHelping, settings))
    {
    case FallEvent::TurnedRed:
        TurnRed(player, "nobody came in time");
        if (!someone)
        {
            lock.unlock();
            LetGo(player, "unconscious and nobody left to help");
            return;
        }
        break;
    case FallEvent::Expired:
        lock.unlock();
        LetGo(player, "nobody came in time");
        return;
    default:
        break;
    }
    const double whole = StageSeconds(g_clock.stage, settings);
    ShowHelpUpRing(player);
    DressHelpUpRing(player->GetFormID(), g_red, static_cast<float>(g_clock.left), static_cast<float>(whole),
                    helped || selfHelping, helped || selfHelping);
}

void PlayerFallFrame(float delta)
{
    auto *player = RE::PlayerCharacter::GetSingleton();
    if (!player || g_stage != Stage::Down)
        return;
    const Settings &settings = CurrentSettings();
    // No health of its own coming back while down.
    player->UpdateRegenDelay(RE::ActorValue::kHealth, 1.0f);
    std::unique_lock lock(g_lock);
    // Stood by water, a stagger, a fall: on the knees again, once landed.
    g_sinceIdle += delta;
    const auto *state = player->AsActorState();
    // Not while a helper's animation has them: it is what stands them.
    if (!g_limp && g_sinceIdle > 0.5f && !InHelpersAnimation(player->GetFormID()) && OnFeet(player) && !player->IsInMidair() && !(state && state->IsSwimming()))
    {
        g_sinceIdle = 0.0f;
        PlayIdle(player, "BleedoutStart");
    }
    if (g_red || !settings.selfRevive)
    {
        WantHelpKey(false);
        return;
    }
    // The help key held: standing themself up.
    WantHelpKey(true);
    if (HelpKeyHeld())
    {
        g_self += delta / static_cast<float>((std::max)(0.5, settings.selfReviveSeconds));
        UpdateHelpUpRing(player->GetFormID(), (std::min)(g_self, 1.0f),
                         1.0f / static_cast<float>((std::max)(0.5, settings.selfReviveSeconds)));
        KeyInHelpUpRing(player->GetFormID(), RingKey::Bright, HelpKeyLabel());
        if (g_self >= 1.0f)
        {
            lock.unlock();
            Stand(player, settings.selfReviveHealthPercent / 100.0f, "stood by themself");
        }
    }
    else
    {
        UpdateHelpUpRing(player->GetFormID(), (std::min)(g_self, 1.0f), 0.0f);
        KeyInHelpUpRing(player->GetFormID(), RingKey::Dim, HelpKeyLabel());
    }
}

void PlayerFallBeforeSave()
{
    auto *player = RE::PlayerCharacter::GetSingleton();
    if (player && g_stage == Stage::Down)
    {
        std::lock_guard lock(g_lock);
        SetLimp(player, false); // the save holds no paralysis; the next frame puts it back
        g_limp = false;
    }
}

void ResetPlayerFall()
{
    std::lock_guard lock(g_lock);
    g_stage = Stage::Up;
    g_red = false;
    g_limp = false;
    g_self = 0.0f;
}

} // namespace fhu::game
