// SKSE entry point. No trampoline and no plugin file. Three vtable slots are
// taken: the player's update (game/PlayerPulse.cpp), the animation events
// of characters (game/RunMode.cpp) and the update of the game's bleedout
// camera (game/DownCamera.cpp). What is changed in the game, and when it
// is taken off again, is listed in MODDING.md. What the mod decides is tested under Catch2 (tests/); the
// plugin links the same fhu_core the tests do.

#include "core/Version.h"
#include "game/CombatArea.h"
#include "game/DownCamera.h"
#include "game/Falls.h"
#include "game/PlayerFall.h"
#include "game/FoeTurn.h"
#include "game/Glow.h"
#include "game/HelpKey.h"
#include "game/HelpUp.h"
#include "game/HelpUpPair.h"
#include "game/HelpUpRing.h"
#include "game/Log.h"
#include "game/Menu.h"
#include "game/OwnFall.h"
#include "game/PairCamera.h"
#include "game/Partners.h"
#include "game/PlayerDown.h"
#include "game/PlayerPulse.h"
#include "game/Save.h"
#include "game/Settings.h"
#include "game/State.h"
#include "game/Tick.h"
#include "game/PlayerHeal.h"
#include "game/RunMode.h"
#include "game/RunOrder.h"

namespace
{

void OnMessage(SKSE::MessagingInterface::Message *message)
{
    switch (message->type)
    {
    case SKSE::MessagingInterface::kDataLoaded:
        fhu::log::info("data loaded");
        fhu::game::InstallTick();
        fhu::game::InstallPlayerHeal();
        fhu::game::InstallMenu();
        fhu::game::InstallHelpUpRings();
        fhu::game::InstallPlayerPulse();
        fhu::game::InstallPairs(); // after the pulse it runs on
        fhu::game::InstallRunFilter();
        fhu::game::InstallHelpKey();
        fhu::game::InstallPlayerDown();
        fhu::game::InstallPartners(); // before the own fall, which makes way for them
        fhu::game::InstallOwnFall();
        fhu::game::InstallPlayerFall();
        fhu::game::InstallDownCamera();
        fhu::game::InstallPairCamera();
        break;

    // Before the game writes a save: no area of ours may be in it switched
    // on or carrying our mark (game/CombatArea.h has why). Whoever is on
    // their way to someone carries on -- the next look gives them a new area
    // -- so a save, an autosave included, costs the fallen nothing. (Until
    // 2026-12-12 it ended every attempt, and the ring began again from
    // empty.)
    case SKSE::MessagingInterface::kSaveGame:
    {
        const auto lock = fhu::game::LockState();
        fhu::game::FallsBeforeSave();
        fhu::game::PlayerFallBeforeSave();
        fhu::game::OrphanAllAreas();
        // No order of ours in a save: the next look gives it back.
        fhu::game::EndAllRunOrders("a save");
        fhu::game::ReleaseAllRunnerStyles();
        fhu::game::LetFallenGo("a save");
        fhu::game::LetFallenStandBeforeSave();
        fhu::game::OwnFallBeforeSave();
        fhu::game::ForgetGlowsBeforeSave();
        break;
    }

    // Before the game leaves this one for another save: nobody is on their
    // way to anyone any more.
    case SKSE::MessagingInterface::kPreLoadGame:
    {
        const auto lock = fhu::game::LockState();
        fhu::game::EndAllHelpUps("loading");
        // Given back now: a load that fails leaves this game as it was.
        fhu::game::FallsBeforeSave();
        fhu::game::EndAllRunOrders("loading");
        fhu::game::ReleaseAllRunnerStyles();
        fhu::game::EndAllRunClear();
        fhu::game::LetFallenGo("loading");
        fhu::game::OrphanAllAreas();
        fhu::game::OwnFallBeforeLoad();
        fhu::game::ForgetHealOnPlayer();
        fhu::game::ForgetPartners();
        break;
    }

    // A break in the game's own timeline. The ini is read again, so a number
    // changed between two loads takes effect without restarting the game.
    // The save's records are read by now: SKSE reverts, loads, and only then
    // sends this.
    case SKSE::MessagingInterface::kPostLoadGame:
    case SKSE::MessagingInterface::kNewGame:
    {
        const bool newGame = message->type == SKSE::MessagingInterface::kNewGame;
        // SKSE hands the load's outcome over as the pointer's own value, not
        // through it. Taken for a load all the same until 0.3.0 (seen
        // 2026-12-13: "a save is loaded", and the own fall's flag went on a
        // player at the main menu).
        const bool loaded = newGame || message->data != nullptr;
        if (newGame)
            fhu::log::info("a new game begins");
        else if (loaded)
            fhu::log::info("a save is loaded");
        else
            fhu::log::warn("loading a save FAILED -- the own fall stays off until a game is loaded");
        fhu::log::debug("load message: data {}, length {}", message->data, message->dataLen);

        const auto lock = fhu::game::LockState();
        fhu::game::LoadSettings();
        fhu::game::ForgetPlayerDown();
        fhu::game::ResetHelpUps();
        fhu::game::ResetTick();
        if (newGame)
            fhu::game::OwnFallBeforeLoad();
        // Off since the load began (kPreLoadGame): left off when it failed.
        if (loaded)
            fhu::game::OwnFallAfterLoad();
        if (const std::string sos = fhu::game::ShadowOfSkyrimQuestState(); !sos.empty())
            fhu::log::info("{}", sos);
        fhu::game::SetGlowOn(fhu::game::CurrentDistances().glow);
        break;
    }

    default:
        break;
    }
}

} // namespace

SKSEPluginLoad(const SKSE::LoadInterface *skse)
{
    // Our own file first, so that everything after it can say what it does.
    // The game library is told not to open a log of its own: it would be the
    // same FollowerHelpUp.log, opened afresh over ours.
    fhu::log::Init();
    SKSE::Init(skse, {.log = false});

    fhu::log::info("{} {} loaded (game {})", fhu::kModName, fhu::Version(), skse->RuntimeVersion().string("."));
    fhu::log::info("with Ultimo Aliento 0.6: two stages of a fall, wounds, fire rings");
    fhu::game::LoadSettings();

    // The run distances live in the co-save: SKSE is told now, before any
    // save can be loaded.
    fhu::game::RegisterSaveData();

    if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage))
        fhu::log::error("could not register for SKSE's messages -- nothing of the mod will start");

    return true;
}
