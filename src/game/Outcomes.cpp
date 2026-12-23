#include "game/Outcomes.h"

#include "game/FallenHold.h"
#include "game/Log.h"
#include "game/OwnFall.h"
#include "game/Partners.h"
#include "game/Party.h"
#include "game/PlayTime.h"
#include "game/Tick.h"

#include <algorithm>
#include <mutex>

namespace fhu::game
{
namespace
{

FallOutcomes g_outcomes; // game thread

std::mutex g_takeLock; // over g_takes and g_fellAgain
std::vector<TakenFall> g_takes;
std::vector<std::uint32_t> g_fellAgain; // went into bleedout, by the engine's word

// Whether this fall is ours to tell of: the player's by the own fall, until it
// is lost; a follower's in the engine's own bleedout (not a mod's of case A,
// not Acheron's).
FallLook LookAt(RE::Actor *actor, bool player)
{
    FallLook look;
    look.id = actor->GetFormID();
    look.dead = actor->IsDead();
    const Hold hold = HoldOf(actor);
    look.down = hold != Hold::None;
    look.ours = player ? PlayerDownByOwnFall() && !PlayerFallLost() : hold == Hold::Engine;
    return look;
}

} // namespace

void HearFollowerTake(std::uint32_t id, std::string_view mod)
{
    {
        const std::scoped_lock lock(g_takeLock);
        g_takes.push_back({id, std::string(mod)});
    }
    RouseTick();
}

void HearBleedout(std::uint32_t id)
{
    const std::scoped_lock lock(g_takeLock);
    g_fellAgain.push_back(id);
}

std::vector<TakenFall> TakeFollowers()
{
    std::vector<TakenFall> heard;
    std::vector<std::uint32_t> fell;
    {
        const std::scoped_lock lock(g_takeLock);
        heard.swap(g_takes);
        fell.swap(g_fellAgain);
    }
    // First the new falls, then the takes: a mod that takes as they fall
    // takes the new one.
    for (const std::uint32_t id : fell)
        if (g_outcomes.FellAgain(id))
        {
            auto *actor = RE::TESForm::LookupByID<RE::Actor>(id);
            log::info("consequence: {} went into bleedout again -- the fall a mod took is over (no look saw them "
                      "up); this one is ours",
                      actor ? NameAndId(actor) : fmt::format("{:08X}", id));
        }
    std::vector<TakenFall> taken;
    for (TakenFall &one : heard)
    {
        auto *actor = RE::TESForm::LookupByID<RE::Actor>(one.id);
        const std::string who = actor ? NameAndId(actor) : fmt::format("{:08X}", one.id);
        // Taken as they fall, before our look told of it: ours if the engine
        // holds them, as a look would say.
        const bool oursNow = actor && !actor->IsDead() && !actor->IsPlayerRef() && actor->IsPlayerTeammate() &&
                             HoldOf(actor) == Hold::Engine;
        if (g_outcomes.Take(one.id, oursNow, ReadPlayTime().seconds))
        {
            log::info("consequence: \"{}\" takes the fall of {} -- our help lets go of them", one.mod, who);
            taken.push_back(std::move(one));
        }
        else
            log::info("consequence: \"{}\" would take the fall of {}, but {} -- not taken", one.mod, who,
                      g_outcomes.Taken(one.id) ? "it is taken already"
                                               : "they are not down by a fall of ours (up, dead, or another's)");
    }
    return taken;
}

void LookOutcomes(RE::PlayerCharacter *player, const std::vector<RE::Actor *> &followers, double now)
{
    std::vector<FallLook> looks;
    looks.reserve(followers.size() + 1);
    if (player)
        looks.push_back(LookAt(player, true));
    for (RE::Actor *actor : followers)
        if (actor && actor != player && actor->Is3DLoaded())
            looks.push_back(LookAt(actor, false));
    std::vector<std::uint32_t> taken;
    for (const FallLook &look : looks)
        if (g_outcomes.Taken(look.id))
            taken.push_back(look.id);
    const std::vector<FallNews> told = g_outcomes.Step(looks, now);
    for (const std::uint32_t id : taken)
        if (!g_outcomes.Taken(id))
        {
            const auto look = std::ranges::find(looks, id, &FallLook::id);
            auto *actor = RE::TESForm::LookupByID<RE::Actor>(id);
            log::info("consequence: the fall a mod took of {} is over -- {}",
                      actor ? NameAndId(actor) : fmt::format("{:08X}", id),
                      look->dead ? "dead" : "seen on their feet; the next fall is ours");
        }
    for (const FallNews &news : told)
    {
        auto *actor = RE::TESForm::LookupByID<RE::Actor>(news.id);
        const std::string who = actor ? NameAndId(actor) : fmt::format("{:08X}", news.id);
        if (news.kind == FallNews::Kind::Fell)
        {
            SayFell(news.id);
            log::info("consequence: told that {} fell", who);
        }
        else
        {
            SayRose(news.id, Word(news.how), static_cast<float>(news.seconds));
            log::info("consequence: told that {} rose ({}, down {:.1f} s)", who, Word(news.how), news.seconds);
        }
    }
}

void NoteRose(std::uint32_t id, RoseHow how)
{
    g_outcomes.Note(id, how);
}

bool FallTaken(std::uint32_t id)
{
    return g_outcomes.Taken(id);
}

bool OutcomesPending()
{
    return g_outcomes.Pending();
}

void EndPlayerFall()
{
    if (auto *player = RE::PlayerCharacter::GetSingleton())
        g_outcomes.End(player->GetFormID());
}

void ForgetOutcomes()
{
    g_outcomes.Forget();
    const std::scoped_lock lock(g_takeLock);
    g_takes.clear();
    g_fellAgain.clear();
}

} // namespace fhu::game
