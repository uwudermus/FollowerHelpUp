#include "game/PlayerPulse.h"

#include "core/PlayClock.h"
#include "game/Addresses.h"
#include "game/HandLoad.h"
#include "game/HelpUp.h"
#include "game/Falls.h"
#include "game/PlayerFall.h"
#include "game/HelpUpRing.h"
#include "game/Log.h"
#include "game/OwnFall.h"
#include "game/Partners.h"
#include "game/RunOrder.h"

#include <atomic>
#include <chrono>

namespace fhu::game
{
namespace
{

std::atomic<bool> g_known{false};
std::atomic<double> g_lastAt{kNoPulse};

// The player's own update, once a frame on the game thread while the game
// runs (Actor::Update, slot 0xAD of PlayerCharacter's first vtable on SE
// and AE; addr::kPlayerUpdateSlot). Theirs first, then ours.
struct PlayerUpdate
{
    static void Thunk(RE::PlayerCharacter *player, float delta)
    {
        original(player, delta);
        const std::chrono::duration<double> now = std::chrono::steady_clock::now().time_since_epoch();
        g_lastAt.store(now.count(), std::memory_order_relaxed);
        ProjectHelpUpRings();
        // Ultimo Aliento: one kneeling drags themself on (game/Falls.h).
        CrawlFrame();
        PlayerFallFrame(delta);
        KeepOwnFallFlag();
        // The fall's fight from its first frame (game/HelpUp.h).
        NoteFallFrame();
        // A helper under the order back in combat is taken out of it the same
        // frame, not at the next look half a second later. Nothing when no
        // order stands.
        KeepOrderedOutOfCombat();
        // The animation of a raise, and the key in a full ring.
        TickHelpUpFrame(delta);
        // What the two of it hold, out of sight and back.
        TickHands(delta);
        // What it said to mods that speak the API, its lock let go.
        FlushPartnerEvents();
    }
    static inline REL::Relocation<decltype(Thunk)> original;
};

} // namespace

void InstallPlayerPulse()
{
    static std::atomic_flag installed;
    if (installed.test_and_set())
        return;
    if (REL::Module::IsVR())
    {
        log::info("pulse: not taken on VR -- the game's own word on whether it runs is used");
        return;
    }
    REL::Relocation<std::uintptr_t> table{RE::VTABLE_PlayerCharacter[0]};
    PlayerUpdate::original = table.write_vfunc(addr::kPlayerUpdateSlot, PlayerUpdate::Thunk);
    g_known.store(true);
    log::info("pulse: nothing is begun or counted while the player is not being updated (a load, a fade)");
}

bool PlayerPulseKnown() noexcept
{
    return g_known.load(std::memory_order_relaxed);
}

double LastPlayerPulse() noexcept
{
    return g_lastAt.load(std::memory_order_relaxed);
}

} // namespace fhu::game
