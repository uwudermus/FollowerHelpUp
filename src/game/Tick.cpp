#include "game/Tick.h"

#include "core/Distances.h"
#include "core/Wake.h"
#include "game/Acheron.h"
#include "game/HelpUp.h"
#include "game/Log.h"
#include "game/Outcomes.h"
#include "game/Partners.h"
#include "game/Party.h"
#include "game/PlayTime.h"
#include "game/Settings.h"
#include "game/State.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace fhu::game
{

namespace
{

// How often the game is looked at while there is something to see to.
constexpr std::chrono::milliseconds kLookEvery{500};

// Whether to look at all (core/Wake.h): asleep until there may be work.
Wake g_wake;
// Where the pacer waits out its sleep, and what a rouse nudges it with.
std::mutex g_pacerLock;
std::condition_variable g_pacerNudge;
// A look is waiting its turn on the game thread. A load screen can keep it
// waiting a minute, and the pacer must not line up another behind it every
// half second meanwhile.
std::atomic_flag g_lookWaiting;
// The bleedout event could not be listened for: never asleep, a look every
// half second, so that the mod still works.
std::atomic<bool> g_alwaysLooking{false};

// What the log last said, so that it says each change once. Guarded by the
// state lock: whether it said the mod went to sleep, and whether it has said
// who the followers are in this game (the first look says it even when
// there are none).
bool g_saidAsleep = false;
bool g_rosterSaid = false;

// There may be work: awake, and the pacer told so if it is waiting. The
// lock is taken and let go before the nudge so that a pacer just about to
// wait cannot miss it. From any thread.
void Rouse()
{
    g_wake.Rouse();
    {
        const std::scoped_lock lock(g_pacerLock);
    }
    g_pacerNudge.notify_one();
}

// One of the player's teammates went into bleedout: the engine says so, on
// whichever thread it happened, and all this does is wake the mod. Who they
// are and whether anyone can help is for the next look to find out, on the
// game thread.
class BleedoutSink final : public RE::BSTEventSink<RE::TESEnterBleedoutEvent>
{
  public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESEnterBleedoutEvent *event,
                                          RE::BSTEventSource<RE::TESEnterBleedoutEvent> *) override
    {
        if (event && event->actor)
            if (const auto *actor = event->actor->As<RE::Actor>(); actor && (actor->IsPlayerRef() || actor->IsPlayerTeammate()))
            {
                if (actor->IsPlayerRef())
                    log::debug("player: the engine says the player went into bleedout");
                // A new fall: one a mod took before is over (game/Outcomes.h).
                HearBleedout(actor->GetFormID());
                Rouse();
            }
        return RE::BSEventNotifyControl::kContinue;
    }
};
BleedoutSink g_bleedoutSink;

// Who is with the player, kept for the menu's page (which must not walk the
// game's actors itself) and said in the log when it changes. With the
// player: near them (core/Distances.h). A follower told to wait down the
// road is in the loaded world and may still help or be helped by whoever is
// by them, but has no slider until they are back.
void NoteRoster(RE::Actor *player, const std::vector<RE::Actor *> &party)
{
    std::vector<RE::Actor *> beside;
    std::vector<RosterRow> rows;
    for (RE::Actor *actor : party)
    {
        if (!actor->Is3DLoaded() || !IsNearPlayer(player->GetPosition().GetDistance(actor->GetPosition())))
            continue;
        Who who = WhoIs(actor);
        rows.push_back({std::move(who.key), std::move(who.name)});
        beside.push_back(actor);
    }

    if (g_rosterSaid && Roster() == rows)
        return;
    g_rosterSaid = true;
    Roster() = std::move(rows);

    const float iniDistance = CurrentSettings().defaultRunDistance;
    std::string with;
    for (RE::Actor *actor : beside)
    {
        const std::string key = WhoIs(actor).key;
        with += fmt::format("{}{} [{}] runs {:.0f}", with.empty() ? "" : ", ", NameAndId(actor), key,
                            CurrentDistances().For(key, iniDistance));
    }
    // Those left out, so that the log says why someone has no slider.
    std::string away;
    for (RE::Actor *actor : party)
        if (std::ranges::find(beside, actor) == beside.end())
            away += fmt::format("{}{} ({:.0f} away)", away.empty() ? "" : ", ", NameAndId(actor),
                                player->GetPosition().GetDistance(actor->GetPosition()));
    log::info("followers with the player: {}{}", with.empty() ? "none" : with,
              away.empty() ? "" : fmt::format("; not near, no slider: {}", away));
}

// One look at the game. Game thread.
void Look()
{
    // Before anything is read: a follower who goes down while this look is
    // under way must not be slept through.
    const std::uint32_t mark = g_wake.Mark();
    const auto lock = LockState();

    if (!CurrentSettings().enabled)
    {
        g_wake.RestIfQuiet(mark);
        return;
    }

    // No player in the world means the main menu or a load screen: still
    // awake, for the first look at the game once it is there.
    auto *player = RE::PlayerCharacter::GetSingleton();
    if (!player || !player->Is3DLoaded())
        return;

    if (g_saidAsleep)
    {
        g_saidAsleep = false;
        log::debug("tick: awake");
    }

    const std::vector<RE::Actor *> party = PartyNearby();
    NoteRoster(player, party);

    // The clock is read at every look, running or not, so that it sees a
    // pause as a pause. While the game stands still nothing of ours moves
    // either; still awake, it goes on when the game does.
    const PlayTime time = ReadPlayTime();
    if (!time.running)
        return;

    // Nobody down, nobody on their way, nothing to remember of this fight:
    // asleep until the engine says a follower went down.
    if (TickHelpUps(time.seconds, party) || g_alwaysLooking.load())
        return;
    g_wake.RestIfQuiet(mark);
    if (!g_wake.Awake())
    {
        g_saidAsleep = true;
        log::debug("tick: nothing to see to -- asleep until a follower goes down");
    }
}

// The pacer: a thread of our own that does no work and touches nothing of
// the game's. Asleep, it waits to be nudged and costs nothing; awake, it asks
// the game thread for a look every half second, through SKSE's task queue,
// which is where the game may be read and changed. It runs for as long as
// the game does -- an SKSE plugin is never unloaded -- so nothing ever joins
// it.
void Pace()
{
    for (;;)
    {
        {
            std::unique_lock lock(g_pacerLock);
            g_pacerNudge.wait(lock, [] { return g_wake.Awake(); });
        }
        std::this_thread::sleep_for(kLookEvery);
        if (!g_wake.Awake() || g_lookWaiting.test_and_set())
            continue;
        const auto *tasks = SKSE::GetTaskInterface();
        if (!tasks)
        {
            g_lookWaiting.clear();
            continue;
        }
        tasks->AddTask([] {
            g_lookWaiting.clear();
            Look();
            FlushPartnerEvents(); // no lock held here
        });
    }
}

} // namespace

void InstallTick()
{
    static std::atomic_flag installed;
    if (installed.test_and_set())
        return;

    if (auto *events = RE::ScriptEventSourceHolder::GetSingleton())
    {
        events->AddEventSink<RE::TESEnterBleedoutEvent>(&g_bleedoutSink);
        log::info("tick: asleep until a follower goes into bleedout, then every {} ms while there is someone to help",
                  kLookEvery.count());
    }
    else
    {
        g_alwaysLooking.store(true);
        log::warn("tick: the game's events cannot be listened for -- looking every {} ms instead",
                  kLookEvery.count());
    }

    // shortcut: Acheron defeats without a bleedout event to wake on, so with it
    // loaded the tick looks every half second; listen to OnActorDefeated if this ever costs.
    if (AcheronLoaded())
    {
        g_alwaysLooking.store(true);
        log::info("tick: Acheron is loaded -- looking every {} ms, since its defeats send no bleedout event",
                  kLookEvery.count());
    }

    std::thread(Pace).detach();
}

void RouseTick()
{
    Rouse();
}

void ResetTick()
{
    g_rosterSaid = false;
    g_saidAsleep = false;
    // One look at the game just loaded: who the followers are, and whether
    // the save was made with one of them already down.
    Rouse();
}

} // namespace fhu::game
