#include "game/OwnFall.h"
#include "game/PlayerFall.h"
#include "game/Settings.h"

#include "core/Distances.h"
#include "core/OwnFall.h"
#include "game/HelpUp.h"
#include "game/Log.h"
#include "game/Outcomes.h"
#include "game/Partners.h"
#include "game/PlayerDown.h"
#include "game/PlayerHeal.h"
#include "game/PlayTime.h"
#include "game/Settings.h"
#include "game/State.h"
#include "game/Tick.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace fhu::game
{
namespace
{

// Death-alternative mods this mod does not support, by the file each brings
// (studied 2026-12-12/13).
// With any of them the own fall stays off: they decide what a fall is, and
// some write the same essential flag.
struct Plugin
{
    const char *file;
    const char *name; // for the menu
};
constexpr Plugin kOtherDeathPlugins[] = {{"DeathDefianceSystem.esl", "Death Defiance System"},
                                         {"LastManStanding.esp", "Last Man Standing"},
                                         {"StayInTheFight.esp", "Stay in the Fight"}};
struct Dll
{
    const wchar_t *file;
    const char *name;
};
constexpr Dll kOtherDeathDlls[] = {{L"PriceOfDefeat.dll", "Price of Defeat"},
                                   {L"PlayerSelfRevive.dll", "Player Self Revive"}};

std::atomic<bool> g_otherDeathMod{false};
// The unsupported ones found, by name, for the menu (written once at data load).
std::mutex g_otherNamesLock;
std::vector<std::string> g_otherNames;
// RevengeRespawn.esp without the handshake: a version before 1.4.
std::atomic<bool> g_oldRevengeRespawn{false};
// Revenge and Respawn (RevengeRespawn.esp, the respawn mod whose player script
// waits to be told): its two handshake globals, found at data load, and whether
// it is paired. RevengeRespawn.esp in the load order without them is an older
// Revenge and Respawn, which cannot be handed a defeat: it counts as any other
// death-alternative mod (own fall off).
RE::TESGlobal *g_rrState{nullptr}; // DefeatRevenge_FhuState -- written here: 0, 1 held, 2 defeated
RE::TESGlobal *g_rrTaken{nullptr}; // DefeatRevenge_FhuTaken -- read here: 1 = taken
std::atomic<bool> g_revengeRespawn{false};
// The menu's switch, as saved (core/Distances.h), and the mod switched on in
// the ini: read here from the player's update, which takes no lock; told on
// each load and each click, and off from the start of a load to its end.
std::atomic<bool> g_switch{false};
RE::TESQuest *g_brawl{nullptr}; // DGIntimidateQuest, Skyrim.esm 0x47AE6
RE::TESRace *g_werewolf{nullptr};    // WerewolfBeastRace, Skyrim.esm 0xCDD84
RE::TESRace *g_werebear{nullptr};    // DLC2WerebearBeastRace, Dragonborn.esm 0x01E17B;
                                     // the player only becomes one through Growl
                                     // (https://www.nexusmods.com/skyrimspecialedition/mods/31245)
RE::TESRace *g_vampireLord{nullptr}; // DLC1VampireBeastRace, Dawnguard.esm 0x283A

// The flag is ours: we set it, and take it off again.
std::atomic<bool> g_owned{false};
// The wait is over and the player is being let die: the flag stays off.
std::atomic<bool> g_dying{false};
std::atomic<bool> g_killedOnce{false};
std::atomic<double> g_killedAt{0.0}; // steady clock
// The handoff to Revenge and Respawn: the player is left lying down for its
// respawn flow. What FHU held when it handed over -- its no-recovery lock and
// its saving lock -- is remembered, so the kill fallback can give it all back
// to LetDie and the fall dies as before.
std::atomic<bool> g_handedRecovery{false};
std::atomic<bool> g_handedSaving{false};
std::atomic<bool> g_handedOff{false}; // the defeat is handed to Revenge and Respawn, or to a taker
// A taker of the API's case B (game/Partners.h, TakerMods; Revenge and Respawn
// not paired): FHU_Defeat said, its FHU_Take waited for; taken; and our
// essential flag left on the player through the wait, given back or taken off
// as the wait ends. After its take the player is the taker's, and switching
// the own fall off ends the fall (MODDING.md).
std::atomic<bool> g_takerWaiting{false};
std::atomic<bool> g_defeatTaken{false};
std::atomic<bool> g_handedEssential{false};
std::atomic<bool> g_takerOwns{false};
// Our flag taken off for a save while a taker had the player: put back once.
std::atomic<bool> g_essentialSaved{false};
// The same with the no-recovery flag left on for the handoff.
std::atomic<bool> g_recoverySaved{false};
std::mutex g_takerLock; // over g_takerName
std::string g_takerName;
// The switch was turned off: a player lying down by it dies (the way out of
// a fall gone wrong, as Last Man Standing's give-up key).
std::atomic<bool> g_giveUp{false};
// How often the engine took the flag off on its own while it was ours.
std::atomic<int> g_engineCleared{0};
// Taken off for a save: put back on the next frame, said at debug.
std::atomic<bool> g_saved{false};

// The hold while the player lies there by the own fall: the actor's
// no-recovery flag, without which the engine stands a player left alone
// up with full health in about two seconds (own-fall-3, 2026-12-13; Price
// of Defeat sets it every frame for the same reason), and saving switched
// off (Shadow of Skyrim and Death Alternative do the same). Each ours only
// if we set it.
std::atomic<bool> g_holding{false};
std::atomic<bool> g_blockingSaves{false};
std::atomic<int> g_holdLost{0};
// The health at which the engine stands the player up, from the last look:
// healed to it by anything but us (a spell, a potion), the hold lets go.
std::atomic<float> g_standsAt{1.0e9f};
// Let go for a heal this fall: not held again until they are up.
std::atomic<bool> g_healed{false};
// Standing up from the engine's bleedout, the player is healed to full by
// the engine itself, a follower is not (seen 2026-12-13: raised to 113,
// 376 of 376 half a second later). For a while after our raise, health
// above what the raise gave is taken back, once.
std::atomic<float> g_keepTo{-1.0f};
std::atomic<double> g_keepUntil{0.0}; // steady clock
constexpr double kKeepSeconds = 2.0;

// Whose fall it is, settled once on the frame the player goes into bleedout
// and not asked again until they are out of it (found reading the code,
// 2026-12-13: asked afresh each frame, a brawl lost became "ours" the moment
// its quest let the player go, still lying there -- held down with the tick
// asleep, or let die at the wait). Another's: a brawl, any quest alias
// that makes the player essential itself, or a beast form when the down
// begins. And whether they were in combat on that frame: a fight, even if it
// is over by the first look.
std::atomic<bool> g_engineDown{false};
std::atomic<bool> g_fallForeign{false};
std::atomic<bool> g_fallInCombat{false};

RrHandshake g_rr;
OwnFallWait g_wait;
bool g_wasDown{false};
double g_lastSaid{-100.0};

// Revenge and Respawn holds this down itself, not through the handshake's claim: its
// own route (a beast-form fall, for one). It writes State 3 before it holds the
// player and clears it when the down is over; the own fall keeps out in between.
bool RevengeRespawnHolds()
{
    return g_rrState && g_rrState->value > 2.5f;
}

// Paired, a lost fall is no longer ours from the handoff on. Without Revenge
// and Respawn or a taker never true: there a fall being let die stays ours
// until it is over, and a heal in that second still stands the player up
// (harness S5).
bool OverForUs()
{
    return g_rr.Paired() && g_dying.load();
}

// Who takes a lost fall, for the log.
std::string TakerNames()
{
    if (g_revengeRespawn.load())
        return "Revenge and Respawn";
    std::string names;
    for (const std::string &mod : TakerMods())
        names += fmt::format("{}\"{}\"", names.empty() ? "" : " or ", mod);
    return names.empty() ? std::string{"nobody"} : names;
}

// A new fall began: its wait starts clean at the next look. Asked for from
// wherever the fall is noticed (the hit event too), done where the wait lives.
std::atomic<bool> g_freshFall{false};

bool SwitchOn()
{
    // Ultimo Aliento's own player fall takes the place of this one.
    const Settings &settings = CurrentSettings();
    if (settings.downStages && settings.playerFall && !OtherPlayerFall())
        return false;
    return g_switch.load();
}

double SteadySeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

RE::PlayerCharacter *Player()
{
    return RE::PlayerCharacter::GetSingleton();
}

// A brawl goes on: the player fills an alias of the brawl quest, whose
// Player alias makes them essential itself (FNAM 0x240). Not IsRunning():
// CommonLib's says yes for a quest merely stopped, and it did so in every
// load of the user's save, with no brawl anywhere (own-fall-1, 2026-12-13).
bool Brawling()
{
    auto *player = Player();
    if (!g_brawl || !player || !g_brawl->IsEnabled())
        return false;
    auto *aliases = player->extraList.GetByType<RE::ExtraAliasInstanceArray>();
    if (!aliases)
        return false;
    RE::BSReadLockGuard guard{aliases->lock};
    for (const auto *instance : aliases->aliases)
        if (instance && instance->quest == g_brawl)
            return true;
    return false;
}

// The quest one of whose aliases makes the player essential itself, if any:
// that quest keeps them alive and stands them up its own way.
const RE::TESQuest *EssentialByAlias()
{
    auto *player = Player();
    auto *aliases = player ? player->extraList.GetByType<RE::ExtraAliasInstanceArray>() : nullptr;
    if (!aliases)
        return nullptr;
    RE::BSReadLockGuard guard{aliases->lock};
    for (const auto *instance : aliases->aliases)
        if (instance && instance->alias && instance->alias->IsEssential())
            return instance->quest;
    return nullptr;
}

// A werewolf, a werebear or a vampire lord: no bleedout of its own (Last Man
// Standing and Death Alternative leave them alone too). The werebear is
// Growl's: the race record is Dragonborn's, and nothing in vanilla enters it.
bool Beast()
{
    auto *player = Player();
    const auto *race = player ? player->GetRace() : nullptr;
    return race && (race == g_werewolf || race == g_werebear || race == g_vampireLord);
}

// The flag is wanted whenever the own fall is on, a brawl or not: a brawl
// keeps the player alive its own way, and the flag only adds to that.
bool FlagWanted()
{
    return OwnFallOn(SwitchOn(), AnyDeathModPresent(), false, Beast()) && !g_dying.load();
}

// The player's record, as the game holds it in memory. The engine works
// the actor's own flag out afresh every frame from this and from quest
// aliases: set on the actor alone it lived less than a frame (own-fall-1,
// 2026-12-13, 60 times a second), so it goes on the record, as Death
// Alternative, Stay In The Fight and Last Man Standing do -- in memory only,
// and off before every save.
RE::TESNPC *Record(RE::PlayerCharacter *player)
{
    return player ? player->GetActorBase() : nullptr;
}

bool FlagSet(RE::PlayerCharacter *player)
{
    const auto *record = Record(player);
    return record && record->actorData.actorBaseFlags.all(RE::ACTOR_BASE_DATA::Flag::kEssential);
}

bool ActorFlagSet(RE::PlayerCharacter *player)
{
    return player->GetActorRuntimeData().boolFlags.all(RE::Actor::BOOL_FLAGS::kEssential);
}

void SetFlag(RE::PlayerCharacter *player, bool on)
{
    auto *record = Record(player);
    if (!record)
        return;
    auto &flags = player->GetActorRuntimeData().boolFlags;
    if (on)
    {
        record->actorData.actorBaseFlags.set(RE::ACTOR_BASE_DATA::Flag::kEssential);
        flags.set(RE::Actor::BOOL_FLAGS::kEssential); // no frame without it
    }
    else
    {
        record->actorData.actorBaseFlags.reset(RE::ACTOR_BASE_DATA::Flag::kEssential);
        flags.reset(RE::Actor::BOOL_FLAGS::kEssential);
    }
}

// Off, if it is ours to take off.
void TakeFlagOff(const char *why)
{
    auto *player = Player();
    if (!player || !g_owned.exchange(false))
        return;
    SetFlag(player, false);
    log::debug("own fall: essential flag off ({})", why);
}

int LifeState(RE::PlayerCharacter *player)
{
    const auto *state = player->AsActorState();
    return state ? static_cast<int>(state->GetLifeState()) : -1;
}

float Health(RE::PlayerCharacter *player)
{
    auto *owner = player->AsActorValueOwner();
    return owner ? owner->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
}

bool EngineDown(RE::PlayerCharacter *player)
{
    const auto *state = player->AsActorState();
    return state && state->IsBleedingOut() && !player->IsDead();
}

auto &BoolFlags(RE::PlayerCharacter *player)
{
    return player->GetActorRuntimeData().boolFlags;
}

auto &CharGenFlags(RE::PlayerCharacter *player)
{
    return player->GetGameStatsData().byCharGenFlag;
}

// Into bleedout or out of it since the last frame: whose fall it is.
void NoteFall(RE::PlayerCharacter *player)
{
    const bool down = EngineDown(player);
    if (g_engineDown.exchange(down) == down)
        return;
    if (!down)
    {
        g_fallForeign = false;
        g_fallInCombat = false;
        return;
    }
    const bool brawl = Brawling();
    const RE::TESQuest *quest = brawl ? nullptr : EssentialByAlias();
    // A down that begins in beast form is never the own fall's, even when the
    // race flips back to human while the player still lies there (a death mod
    // reverting a vampire lord at bleedout entry): latched with the rest of
    // "another's doing" for the whole fall. A fresh fall also starts its wait
    // clean: the tick can fall asleep before it sees the player up after a
    // handoff to Revenge and Respawn.
    const bool beast = Beast();
    g_freshFall = true;
    g_fallForeign = brawl || quest || beast;
    g_fallInCombat = player->IsInCombat();
    if ((brawl || quest) && SwitchOn())
        log::info("own fall: the player is down by another's doing ({}) -- left to it for this fall",
                  brawl ? std::string("a brawl")
                        : fmt::format("an essential alias of quest {:08X}", quest->GetFormID()));
    else if (beast && SwitchOn())
        log::info("own fall: the player went down in beast form -- left to it for this fall");
}

// The hold off, what of it is ours.
void LetGo(RE::PlayerCharacter *player, const char *why)
{
    if (!player)
        return;
    const bool held = g_holding.exchange(false);
    if (held)
        BoolFlags(player).reset(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
    const bool blocked = g_blockingSaves.exchange(false);
    if (blocked)
        CharGenFlags(player).reset(RE::PlayerCharacter::ByCharGenFlag::kDisableSaving);
    if (held || blocked)
        log::info("own fall: hold off and saving allowed again ({})", why);
}

// Just up from our raise or a heal: the engine's full heal taken back to
// what was given, once; nothing after the window, nor while still down.
void KeepRaisedHealth(RE::PlayerCharacter *player)
{
    if (OverForUs())
    {
        g_keepTo = -1.0f;
        return;
    }
    const float keepTo = g_keepTo.load();
    if (keepTo < 0.0f)
        return;
    if (SteadySeconds() > g_keepUntil.load() || player->IsDead())
    {
        g_keepTo = -1.0f;
        return;
    }
    if (EngineDown(player))
        return;
    const float health = Health(player);
    if (health <= keepTo + 1.0f)
        return;
    if (auto *owner = player->AsActorValueOwner())
        owner->DamageActorValue(RE::ActorValue::kHealth, health - keepTo);
    log::info("own fall: the engine healed the player to {:.0f} on standing; taken back to {:.0f}", health, keepTo);
    g_keepTo = -1.0f;
}

// The handoff is over (Revenge and Respawn's respawn has stood the player up):
// the next fall is a fall again, the saving lock FHU left on the player for
// the handoff is taken back off, and the handshake is told the fall is over
// (State 0). Only a handoff: a kill still under way (LetDie) is left to LetDie
// and its 1 s retry -- clearing g_dying there would let the own fall set the
// essential flag again before the death has landed.
void NoteUpAgain(RE::PlayerCharacter *player)
{
    if (!g_handedOff.load() || !g_dying.load() || EngineDown(player) || player->IsDead())
        return;
    g_dying = false;
    g_handedOff = false;
    // Up with the no-recovery flag we left for a taker still on (one that stood
    // them up some other way): ours to take off. Not with Revenge and Respawn,
    // which keeps its own pin on the same flag: the bit cannot tell whose.
    if (g_handedRecovery.exchange(false) && !g_revengeRespawn.load() &&
        BoolFlags(player).all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery))
    {
        BoolFlags(player).reset(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
        log::info("own fall: the handoff fall is over -- the no-recovery flag left for it taken off");
    }
    g_recoverySaved = false;
    g_takerWaiting = false;
    g_takerOwns = false;
    g_essentialSaved = false;
    // Up with our flag still left on for a taker: ours again.
    if (g_handedEssential.exchange(false))
        g_owned = true;
    if (g_handedSaving.exchange(false))
    {
        CharGenFlags(player).reset(RE::PlayerCharacter::ByCharGenFlag::kDisableSaving);
        log::info("own fall: the handoff fall is over -- saving allowed again");
    }
    if (g_rr.Up() == RrStep::Clear && g_rrState && g_rrState->value < 2.5f)
        g_rrState->value = 0.0f;
}

// While down by the own fall: held there and no saving; otherwise let go.
// Down by the own fall at the last frame: a heal left pending from a fall
// is forgotten once they stand (harness S4: a heal in the raise's own tick
// stood the player up from the next fall at once).
std::atomic<bool> g_heldLastFrame{false};

void KeepHold(RE::PlayerCharacter *player, bool down)
{
    if (!down)
    {
        // Not while the death is being done: a heal in that window still
        // stands them up, as before (harness S5).
        if (g_heldLastFrame.exchange(false) && !g_dying.load())
            ForgetHealOnPlayer();
        g_healed = false;
        g_standsAt = 1.0e9f;
        LetGo(player, "not down by the own fall");
        return;
    }
    g_heldLastFrame = true;
    if (g_healed.load())
        return;
    if (g_holding.load() && Health(player) >= g_standsAt.load())
    {
        // Healed past the mark by something of the game's (a spell): let
        // the engine stand them up, as it does a follower.
        log::info("own fall: healed to {:.0f} (stands at {:.0f}) -- the engine may stand them up", Health(player),
                  g_standsAt.load());
        g_healed = true;
        g_keepTo = Health(player);
        g_keepUntil = SteadySeconds() + kKeepSeconds;
        NoteRose(player->GetFormID(), RoseHow::Healed);
        LetGo(player, "healed");
        return;
    }
    auto &flags = BoolFlags(player);
    if (!flags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery))
    {
        if (g_holding.load())
        {
            // Revenge and Respawn clears its own no-recovery pin the moment it
            // reads the claim (State 1): when FHU's frame set the flag first,
            // that clear is the hand-over arriving, not the flag lost. Put it
            // back quietly. Any other clear still counts and warns.
            if (g_rr.Claimed() && g_revengeRespawn.load())
                log::debug("own fall: no-recovery cleared by Revenge and Respawn's claim; put back");
            else
            {
                const int times = ++g_holdLost;
                if (times <= 3 || times % 50 == 0)
                    log::warn("own fall: the no-recovery flag was taken off (time {}); put back", times);
            }
        }
        else
        {
            log::info("own fall: holding the player down (no recovery, no saving; save flags were {:#x})",
                      CharGenFlags(player).underlying());
            // The hold ends only by a look: the tick is woken here too,
            // not left to the game's bleedout event alone.
            RouseTick();
        }
        flags.set(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
        g_holding = true;
    }
    auto &chargen = CharGenFlags(player);
    if (!g_blockingSaves.load() && !chargen.all(RE::PlayerCharacter::ByCharGenFlag::kDisableSaving))
    {
        chargen.set(RE::PlayerCharacter::ByCharGenFlag::kDisableSaving);
        g_blockingSaves = true;
    }
}

// The flag off and the kill asked for; the pulse makes sure of it.
void LetDie(RE::PlayerCharacter *player, const char *why)
{
    log::info("own fall: {} -- the player dies", why);
    g_dying = true;
    LetGo(player, why);
    TakeFlagOff(why);
    g_killedOnce = false;
    g_killedAt = SteadySeconds();
    player->KillImpl(nullptr, 0.0f, true, false);
}

// The fall is lost and Revenge and Respawn or a taker is paired: hand it the
// defeat instead of killing the player -- Revenge and Respawn by its globals
// (State 2, Taken 0; it answers Taken 1), a taker by FHU_Defeat (it answers
// FHU_Take). Revenge and Respawn's
// respawn follows, so the hold goes over with the defeat: the no-recovery flag
// is left on the player for Revenge and Respawn (set here if nothing holds it
// any more -- its own pin is released on the claim), to clear when it restores
// the vitals; the saving lock stays on the player but is remembered here and
// taken off when the fall is over (NoteUpAgain); the essential flag is not
// taken off -- Revenge and Respawn keeps the player essential (the kill
// fallback clears it if no answer comes). Whatever of FHU's is still treating
// the player as its own -- attempts with their pairs, the ring, a run order to
// them, a heal waiting to be taken -- is let go at once (EndHelpUpsFor).
void HandOffDefeat(const char *why, double downFor)
{
    const bool rr = g_revengeRespawn.load();
    log::info("own fall: {} -- handing the defeat to {} (down {:.1f} s)", why, TakerNames(), downFor);
    auto *player = Player();
    g_dying = true;
    g_handedOff = true;
    g_handedRecovery = g_holding.exchange(false);
    g_handedSaving = g_blockingSaves.exchange(false);
    // Our essential flag stays on the record: Revenge and Respawn keeps the
    // player essential itself. For a taker it is ours still, on through the
    // wait whatever the last frame left (a save strips it), so that no blow
    // kills them meanwhile; left on at its take, for the taker to take off
    // before a kill (MODDING.md).
    g_owned = false;
    g_essentialSaved = false;
    g_recoverySaved = false;
    if (!rr)
    {
        g_handedEssential = true;
        if (player && !FlagSet(player))
            SetFlag(player, true);
    }
    g_healed = false;
    g_standsAt = 1.0e9f;
    g_keepTo = -1.0f;
    if (player && !BoolFlags(player).all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery))
    {
        // Nothing holds them down just now (Revenge and Respawn's own pin went
        // with the claim): set for the handoff, and let the kill fallback's
        // LetDie take it off again as one of ours.
        BoolFlags(player).set(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
        g_handedRecovery = true;
    }
    // FHU is done with the player: whatever of ours is still on them is let
    // go at once -- an attempt and its pair, the ring, a helper on the way
    // under the run order, a heal waiting to be taken -- so nothing of FHU's
    // stands them up while Revenge and Respawn has the defeat.
    if (player)
        EndHelpUpsFor(player->GetFormID(), rr ? "handed to Revenge and Respawn" : "handed to a mod that takes the fall");
    // In play time: a menu open over the answer must not count as no answer.
    if (g_rr.HandOff(ReadPlayTime().seconds) == RrStep::HandOff)
    {
        if (g_rrState)
            g_rrState->value = 2.0f;
        if (g_rrTaken)
            g_rrTaken->value = 0.0f;
        if (!rr)
        {
            {
                const std::scoped_lock lock(g_takerLock);
                g_takerName.clear();
            }
            g_defeatTaken = false;
            g_takerOwns = false;
            g_takerWaiting = true;
        }
    }
    // Told to every mod: a taker may answer within the seconds; with Revenge
    // and Respawn paired it is its own, and nobody else's to take.
    if (player)
    {
        SayDefeat(player->GetFormID(), rr ? 0.0f : static_cast<float>(RrHandshake::kTakenWaitSeconds));
        EndPlayerFall();
    }
}

// The taker's wait is over: closed under its lock, so that no take is heard
// after this. True when one came all the same.
bool CloseTakerWait()
{
    const std::scoped_lock lock(g_takerLock);
    g_takerWaiting = false;
    return g_defeatTaken.load();
}

// A taker took the player's lost fall: it is theirs. The essential flag (ours,
// left on), the no-recovery flag and the saving lock stay until they stand or
// die (MODDING.md).
void TakerTook()
{
    (void)CloseTakerWait();
    g_takerOwns = true;
    std::string name;
    {
        const std::scoped_lock lock(g_takerLock);
        name = g_takerName;
    }
    log::info("own fall: \"{}\" took the defeat -- the player is theirs (still essential: theirs to take off)", name);
}

// The fall is lost and nobody may take it: told, then the player dies.
void LoseFall(RE::PlayerCharacter *player, const char *why)
{
    SayDefeat(player->GetFormID(), 0.0f);
    EndPlayerFall();
    LetDie(player, why);
}

} // namespace

void InstallOwnFall()
{
    std::string found;
    std::vector<std::string> names;
    if (auto *data = RE::TESDataHandler::GetSingleton())
    {
        for (const Plugin &plugin : kOtherDeathPlugins)
            if (data->LookupModByName(plugin.file))
            {
                found += fmt::format("{}{}", found.empty() ? "" : ", ", plugin.file);
                names.emplace_back(plugin.name);
            }
        // Revenge and Respawn (RevengeRespawn.esp): paired when its two
        // handshake globals are there; without them it is an older Revenge and
        // Respawn that cannot be handed a defeat, so it counts as any other
        // death-alternative mod (own fall off) rather than the two falling
        // over each other.
        if (data->LookupModByName("RevengeRespawn.esp"))
        {
            g_rrState = data->LookupForm<RE::TESGlobal>(0x81C, "RevengeRespawn.esp");
            g_rrTaken = data->LookupForm<RE::TESGlobal>(0x81D, "RevengeRespawn.esp");
            const char *stateID = g_rrState ? g_rrState->GetFormEditorID() : nullptr;
            const char *takenID = g_rrTaken ? g_rrTaken->GetFormEditorID() : nullptr;
            if (stateID && takenID && std::string_view(stateID) == "DefeatRevenge_FhuState" &&
                std::string_view(takenID) == "DefeatRevenge_FhuTaken")
                g_revengeRespawn = true;
            else
            {
                g_rrState = nullptr;
                g_rrTaken = nullptr;
                found += fmt::format("{}{}", found.empty() ? "" : ", ", "RevengeRespawn.esp (old, no handshake)");
                g_oldRevengeRespawn = true;
            }
        }
        g_brawl = data->LookupForm<RE::TESQuest>(0x47AE6, "Skyrim.esm");
        g_werewolf = data->LookupForm<RE::TESRace>(0xCDD84, "Skyrim.esm");
        g_werebear = data->LookupForm<RE::TESRace>(0x01E17B, "Dragonborn.esm");
        g_vampireLord = data->LookupForm<RE::TESRace>(0x283A, "Dawnguard.esm");
    }
    for (const Dll &dll : kOtherDeathDlls)
        if (REX::W32::GetModuleHandleW(dll.file))
        {
            found += fmt::format("{}{}", found.empty() ? "" : ", ", dll.name);
            names.emplace_back(dll.name);
        }
    {
        const std::scoped_lock lock(g_otherNamesLock);
        g_otherNames = std::move(names);
    }
    // One that speaks the API says by a file that it is there (game/Partners.h).
    for (const std::string &mod : PartnerMods())
        found += fmt::format("{}{}", found.empty() ? "" : ", ", mod);
    g_otherDeathMod = !found.empty();
    if (AnyDefeatModLoaded() || !found.empty())
        log::info("own fall: off for good -- a death-alternative mod is installed{}{}",
                  found.empty() ? "" : ": ", found);
    else
        log::info("own fall: can be switched on in the menu (no death-alternative mod installed); brawl quest {}, "
                  "werewolf race {}, werebear race {}, vampire lord race {}",
                  g_brawl ? "found" : "NOT found", g_werewolf ? "found" : "NOT found",
                  g_werebear ? "found" : "NOT found", g_vampireLord ? "found" : "NOT found");
    // A taker (case B) stands where Revenge and Respawn does; Revenge and
    // Respawn first, when both are there.
    g_rr.Paired(g_revengeRespawn.load() || !TakerMods().empty());
    if (!g_revengeRespawn.load() && !TakerMods().empty() && !AnyDeathModPresent())
        log::info("own fall: a lost fall is handed to {} (FHU_Defeat, answered by FHU_Take within {:.0f} s) instead "
                  "of killing the player",
                  TakerNames(), RrHandshake::kTakenWaitSeconds);
    if (g_revengeRespawn.load() && !AnyDeathModPresent())
        log::info("own fall: Revenge and Respawn (RevengeRespawn.esp) is paired: a lost fall is handed to its "
                  "respawn (State 2, Taken 1) instead of killing the player");
}

bool RevengeRespawnPaired() noexcept
{
    return g_revengeRespawn.load();
}

bool PlayerFallLost() noexcept
{
    return g_dying.load();
}

bool OwnFallLying() noexcept
{
    return g_holding.load() || (g_handedOff.load() && g_dying.load());
}

bool HearDefeatTaken(std::string_view mod)
{
    const std::scoped_lock lock(g_takerLock);
    if (!g_takerWaiting.load() || g_defeatTaken.load())
        return false;
    g_takerName = std::string(mod);
    g_defeatTaken = true;
    return true;
}

std::vector<std::string> UnsupportedDeathMods()
{
    const std::scoped_lock lock(g_otherNamesLock);
    return g_otherNames;
}

bool RevengeRespawnTooOld() noexcept
{
    return g_oldRevengeRespawn.load();
}

bool AnyDeathModPresent() noexcept
{
    return AnyDefeatModLoaded() || g_otherDeathMod.load();
}

bool OwnFallActive()
{
    return OwnFallOn(SwitchOn(), AnyDeathModPresent(), Brawling(), Beast());
}

bool PlayerDownByOwnFall()
{
    auto *player = Player();
    if (!player)
        return false;
    NoteFall(player);
    // Not once the fall is over for us (a handoff to Revenge and Respawn): the
    // player still lies in bleedout for a while, but the own fall is done with
    // it -- nobody runs to them, and nothing holds them. Nor while Revenge and
    // Respawn holds the down itself (State 3: its own route, a beast-form fall
    // for one): the own fall keeps out from the claim to the clear, so the
    // re-bleedout of its own revert is not taken for a new fall.
    return OwnFallOn(SwitchOn(), AnyDeathModPresent(), false, Beast()) && EngineDown(player) && !g_fallForeign.load() &&
           !OverForUs() && !RevengeRespawnHolds();
}

void KeepOwnFallFlag()
{
    auto *player = Player();
    if (!player)
        return;
    NoteFall(player);
    // Up again after a handoff (Revenge and Respawn's respawn): back to normal
    // even when the tick is asleep and no look would notice.
    NoteUpAgain(player);
    // The handoff's wait for Revenge and Respawn to answer (Taken 1): once it
    // answers, the defeat is its own; no answer in time and the fall dies as it
    // did before the pairing.
    if (g_dying.load() && g_handedOff.load())
    {
        // State 3 (Revenge and Respawn holding the down itself) answers the handoff
        // as Taken does: it has the player, so the kill fallback must not run while
        // it holds them.
        const bool answered =
            (g_rrTaken && g_rrTaken->value > 0.5f) || RevengeRespawnHolds() || g_defeatTaken.load();
        const RrStep step = g_rr.Poll(answered, ReadPlayTime().seconds);
        if (step == RrStep::Taken && g_revengeRespawn.load())
            log::info("own fall: Revenge and Respawn took the defeat");
        else if (step == RrStep::Taken)
            TakerTook();
        // The wait closed under the taker's lock first: a take that came in the
        // same moment wins over the kill.
        else if (step == RrStep::KillFallback && !g_revengeRespawn.load() && CloseTakerWait())
            TakerTook();
        else if (step == RrStep::KillFallback)
        {
            g_handedEssential = false;
            log::warn("own fall: {} did not take the defeat -- killing as before", TakerNames());
            // Give the locks FHU left back to itself, so LetDie takes them off
            // the player as it always did. The essential flag is on the base
            // record (Revenge and Respawn sets it in its Setup): with it on
            // there is no kill, so it comes off whatever put it there.
            g_holding = g_handedRecovery.exchange(false);
            g_blockingSaves = g_handedSaving.exchange(false);
            g_handedOff = false;
            // Too late for it now: an answer from here on would be a dead player's.
            if (g_rrState && g_rrState->value < 2.5f)
                g_rrState->value = 0.0f;
            if (FlagSet(player))
                SetFlag(player, false);
            LetDie(player, "the defeat was not taken");
        }
    }
    // A save that came all the same during the handoff took FHU's saving lock off
    // the player for the save (OwnFallBeforeSave): put it back while the handoff
    // is still under way, so the rest of it stays save-free too.
    if (g_dying.load() && g_handedOff.load() && g_handedSaving.load())
    {
        auto &chargen = CharGenFlags(player);
        if (!chargen.all(RE::PlayerCharacter::ByCharGenFlag::kDisableSaving))
            chargen.set(RE::PlayerCharacter::ByCharGenFlag::kDisableSaving);
    }
    // And the no-recovery flag left for the handoff, if a save took it off.
    if (g_dying.load() && g_handedOff.load() && g_handedRecovery.load() && g_recoverySaved.exchange(false))
        BoolFlags(player).set(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
    // The same with our flag through a taker's wait; once taken, only what a
    // save took off: the taker may take it off itself, to kill.
    if (g_dying.load() && g_handedOff.load() && g_handedEssential.load() && !FlagSet(player))
        if (const bool saved = g_essentialSaved.exchange(false); saved || !g_takerOwns.load())
            SetFlag(player, true);
    // Unticked while lying there by it: the fall ends the way a lost one does.
    if (g_giveUp.exchange(false))
    {
        const bool owned = g_owned.load(), down = EngineDown(player), foreign = g_fallForeign.load();
        log::info("own fall: switched off -- flag ours {}, in bleedout {}, down by another's doing {}", owned, down,
                  foreign);
        if (down && !foreign && !g_dying.load() && !RevengeRespawnHolds())
        {
            if (g_rr.Paired())
            {
                // The handoff lets go of help-ups (EndHelpUpsFor), which reads lists
                // the menu thread guards with the state lock (ApplyBalance): this
                // pulse runs without it (PlayerPulse); the look that hands off has
                // it already.
                const auto lock = LockState();
                HandOffDefeat("the own fall was switched off while down", 0.0);
            }
            else if (owned)
                LoseFall(player, "the own fall was switched off while down");
        }
        // Handed to a taker (not Revenge and Respawn, whose every way out stands
        // the player up): switched off, the fall ends -- the way out should the
        // taker never stand them up.
        else if (g_dying.load() && g_handedOff.load() && !g_revengeRespawn.load())
        {
            (void)CloseTakerWait();
            log::warn("own fall: switched off while {} -- the player dies",
                      g_takerOwns.load() ? "a taker has the player's fall" : "a taker is waited for");
            g_holding = g_handedRecovery.exchange(false);
            g_blockingSaves = g_handedSaving.exchange(false);
            g_handedOff = false;
            g_takerWaiting = false;
            g_takerOwns = false;
            g_handedEssential = false;
            (void)g_rr.Up();
            if (FlagSet(player))
                SetFlag(player, false);
            LetDie(player, "switched off while a taker had the fall");
        }
    }
    // Asked to die a second ago and still alive: the hard way, once (not when
    // the defeat went to Revenge and Respawn instead of a kill).
    if (g_dying.load() && !g_handedOff.load() && !player->IsDead() && !g_killedOnce.load() &&
        SteadySeconds() - g_killedAt.load() >= 1.0)
    {
        g_killedOnce = true;
        log::warn("own fall: still alive 1 s after the kill (life state {}) -- killing outright", LifeState(player));
        player->KillImmediate();
    }
    const bool downNow = PlayerDownByOwnFall() && !g_dying.load();
    // Revenge and Respawn: told the moment the own fall takes the down (State 1),
    // and told again when a claimed down is over without a defeat (State 0).
    switch (g_rr.Down(downNow))
    {
    case RrStep::Claim:
        if (g_rrState)
            g_rrState->value = 1.0f;
        if (g_rrTaken)
            g_rrTaken->value = 0.0f;
        if (g_revengeRespawn.load())
            log::info("own fall: claiming the down to Revenge and Respawn (State 1)");
        break;
    case RrStep::Clear:
        // State 0 is ours to write; not a 3, which is Revenge and Respawn holding
        // the down itself (it took the down back from a claim that raced it).
        if (g_rrState)
        {
            if (g_rrState->value < 2.5f)
                g_rrState->value = 0.0f;
            else
                log::info("own fall: Revenge and Respawn holds this down itself (State 3) -- letting it go");
        }
        break;
    default:
        break;
    }
    KeepHold(player, downNow);
    KeepRaisedHealth(player);
    if (!FlagWanted())
    {
        TakeFlagOff(g_dying.load() ? "letting the player die" : "the own fall is off");
        return;
    }
    if (FlagSet(player))
    {
        // The record says essential, ours or another's: the engine should
        // follow it on the actor. Counted if it does not.
        if (g_owned.load() && !ActorFlagSet(player))
        {
            const int times = ++g_engineCleared;
            if (times <= 3 || times % 50 == 0)
                log::warn("own fall: the record is essential but the actor is not (time {})", times);
        }
        return;
    }
    if (g_saved.exchange(false))
        log::debug("own fall: essential flag back on after the save");
    else if (g_owned.load())
    {
        const int times = ++g_engineCleared;
        if (times <= 3 || times % 50 == 0)
            log::warn("own fall: something took the record's essential flag off (time {}); put back", times);
    }
    else
        log::info("own fall: essential flag on, on the player's record in memory (health {:.0f})", Health(player));
    SetFlag(player, true);
    g_owned = true;
}

OwnFallEnd StepOwnFall(double now, const OwnFallLook &look)
{
    auto *player = Player();
    if (!player)
        return OwnFallEnd::None;
    const bool down = PlayerDownByOwnFall();
    if (down)
        g_standsAt = look.threshold;
    // In the engine's bleedout with the switch on, and yet not ours: say why, once.
    static bool saidNotOurs = false;
    const bool engineDown = EngineDown(player);
    if (engineDown && SwitchOn() && !down && !g_dying.load() && !saidNotOurs)
        log::info("own fall: the player is in bleedout but not by the own fall -- down by another's doing {}, "
                  "beast form {}, death-alternative mod {}, Revenge and Respawn holds it {}",
                  g_fallForeign.load(), Beast(), AnyDeathModPresent(), RevengeRespawnHolds());
    saidNotOurs = engineDown && !down && !g_dying.load();
    if (down && !g_wasDown)
        log::info("own fall: the player is down (health {:.0f}, stands at {:.0f}, life state {}, in combat {}, in "
                  "combat as they fell {}, party fighting {}, a follower standing {}, every follower down {})",
                  Health(player), look.threshold, LifeState(player), player->IsInCombat(), g_fallInCombat.load(),
                  look.partyFighting, look.followerStanding, look.partyDown);
    if (!down && g_wasDown)
        log::info("own fall: the player is {} after {:.1f} s (health {:.0f}, life state {})",
                  player->IsDead() ? "dead" : engineDown ? "still in bleedout, no longer by the own fall" : "up",
                  g_wait.Since(now), Health(player), LifeState(player));
    // Truly up again (not merely no longer ours, as when the switch went off
    // and the kill is under way): the next fall is a fall again. A handoff to
    // Revenge and Respawn ends the same way, when its respawn stands the
    // player up. Health above zero tells the two apart: a kill under way has
    // health at or below zero and stays LetDie's.
    if (g_handedOff.load())
        NoteUpAgain(player);
    else if (g_dying.load() && !engineDown && !player->IsDead() && Health(player) > 0.0f)
        g_dying = false;
    // While down, every two seconds: what the engine does with a player held this way.
    if (down && now - g_lastSaid >= 2.0)
    {
        g_lastSaid = now;
        log::info("own fall: down {:.1f} s -- health {:.0f} (stands at {:.0f}), life state {}, essential {}, in "
                  "combat {}, party fighting {}, a follower standing {} (one who fought {}), foes of the fall left "
                  "{}, every follower down {}, nobody to come {}, a helper by them {}, on the way {}, waited {:.1f} "
                  "of {:.0f} s, flag lost {} time(s)",
                  g_wait.Since(now), Health(player), look.threshold, LifeState(player), FlagSet(player),
                  player->IsInCombat(), look.partyFighting, look.followerStanding, look.fighterStanding,
                  look.foesLeft, look.partyDown, look.nobodyToCome, look.helped, look.onTheWay, g_wait.Waited(),
                  look.waitSeconds, g_engineCleared.load());
    }
    g_wasDown = down;

    if (g_freshFall.exchange(false))
        g_wait.Forget();
    // Once the fall is over for us (a handoff to Revenge and Respawn), the
    // wait stops: nothing more is decided or raised here.
    const OwnFallEnd end = OverForUs() ? OwnFallEnd::None : g_wait.Step(
        {.down = down, .helped = look.helped, .partyFighting = look.partyFighting,
         .followerStanding = look.followerStanding, .partyDown = look.partyDown,
         .waitSeconds = look.waitSeconds, .foughtAtFall = g_fallInCombat.load(),
         .fighterStanding = look.fighterStanding, .foesLeft = look.foesLeft, .nobodyToCome = look.nobodyToCome},
        now);
    if (end == OwnFallEnd::Die)
    {
        const char *why = g_wait.Death() == OwnFallDeath::Cap         ? "down for the longest a fall may last"
                          : g_wait.Death() == OwnFallDeath::NoFight   ? "no fight in it -- a fall, a trap"
                          : g_wait.Death() == OwnFallDeath::PartyDown ? "every follower in the fight is down too"
                          : g_wait.Death() == OwnFallDeath::NobodyLeft
                              ? "no follower near or in the fight, nobody on the way"
                              : "nobody stood by them in time";
        if (g_rr.Paired())
            HandOffDefeat(why, g_wait.Since(now));
        else
            LoseFall(player, why);
    }
    else if (end == OwnFallEnd::StandUp)
        log::info("own fall: the fight is won and over -- the player stands up ({} of the foes of the fall left, a "
                  "follower who fought standing {})",
                  look.foesLeft, look.fighterStanding);
    return end;
}

void OwnFallBeforeSave()
{
    // Saving should be off while held; should a save come all the same,
    // nothing of the hold may go into it.
    LetGo(Player(), "a save");
    // Should a save come all the same during a handoff, FHU's own saving lock
    // never goes into it: taken off the player for the save, and put back on the
    // next frame (KeepOwnFallFlag) while the handoff is still under way.
    if (auto *player = Player(); player && g_handedSaving.load())
        CharGenFlags(player).reset(RE::PlayerCharacter::ByCharGenFlag::kDisableSaving);
    // Nor the no-recovery flag left for a taker (the game saves it). Not with
    // Revenge and Respawn: its own pin is on the same flag.
    if (auto *player = Player(); player && g_handedRecovery.load() && !g_revengeRespawn.load() &&
                                 BoolFlags(player).all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery))
    {
        BoolFlags(player).reset(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
        g_recoverySaved = true;
    }
    // Nor our flag left on through a taker's wait: put back on the next frame.
    if (auto *player = Player(); player && g_handedEssential.load() && FlagSet(player))
    {
        SetFlag(player, false);
        g_essentialSaved = true;
    }
    if (g_owned.load())
    {
        TakeFlagOff("a save");
        g_saved = true;
    }
}

void ReleaseOwnFallHold(float standWith)
{
    if (!PlayerDownByOwnFall())
        return;
    // Not held again should the engine take a frame to stand them up.
    g_healed = true;
    g_keepTo = standWith;
    g_keepUntil = SteadySeconds() + kKeepSeconds;
    LetGo(Player(), "raised");
}

// A load began and did not finish (OwnFallLoadUnfinished).
static std::atomic<bool> g_loadUnfinished{false};

void OwnFallBeforeLoad()
{
    // Our flag left on for a taker is ours to take off, as g_owned's is below.
    if (auto *player = Player(); player && g_handedEssential.exchange(false) && FlagSet(player))
        SetFlag(player, false);
    g_essentialSaved = false;
    g_loadUnfinished = true;
    g_switch = false;
    g_giveUp = false;
    LetGo(Player(), "a load");
    if (auto *player = Player(); player && g_handedSaving.exchange(false))
        CharGenFlags(player).reset(RE::PlayerCharacter::ByCharGenFlag::kDisableSaving);
    g_handedRecovery = false;
    g_recoverySaved = false;
    g_handedSaving = false;
    g_handedOff = false;
    g_takerWaiting = false;
    g_defeatTaken = false;
    g_handedEssential = false;
    g_takerOwns = false;
    (void)g_rr.Up();
    g_standsAt = 1.0e9f;
    g_healed = false;
    g_keepTo = -1.0f;
    g_holdLost = 0;
    TakeFlagOff("a load");
    g_saved = false;
    g_dying = false;
    g_killedOnce = false;
    g_wasDown = false;
    g_engineDown = false;
    g_fallForeign = false;
    g_fallInCombat = false;
    g_wait.Forget();
}

bool OwnFallLoadUnfinished()
{
    return g_loadUnfinished.load();
}

void SetOwnFallSwitch(bool on)
{
    g_switch = on && CurrentSettings().enabled;
    // Off asks the player lying there to die; on again before that is done takes it back.
    g_giveUp = !g_switch.load();
    log::info("own fall: switch {}, in a brawl {}", g_switch.load() ? "on" : "off", Brawling());
}

void OwnFallAfterLoad()
{
    g_loadUnfinished = false;
    g_switch = CurrentDistances().ownFall && CurrentSettings().enabled;
    // A State/Taken left in the save from the session the game was left in is
    // no fall of ours now: the handshake starts quiet.
    (void)g_rr.Up();
    if (g_rrState)
        g_rrState->value = 0.0f;
    if (g_rrTaken)
        g_rrTaken->value = 0.0f;
    auto *player = Player();
    if (!player)
        return;
    // Read before the next frame puts ours back: what the save itself brought.
    log::info("own fall: {}; the loaded player's record is essential {}, the actor {}, no-recovery {}, saving off {}, "
              "life state {}, in a brawl {} (brawl quest enabled {})",
              !SwitchOn()             ? "off in this save"
              : AnyDeathModPresent() ? "on in this save but OFF: a death-alternative mod is installed"
                                     : "on in this save",
              FlagSet(player) ? "ON" : "off",
              ActorFlagSet(player) ? "ON" : "off",
              BoolFlags(player).all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery) ? "ON" : "off",
              CharGenFlags(player).all(RE::PlayerCharacter::ByCharGenFlag::kDisableSaving) ? "ON" : "off",
              LifeState(player), Brawling(), g_brawl && g_brawl->IsEnabled());
}

} // namespace fhu::game
