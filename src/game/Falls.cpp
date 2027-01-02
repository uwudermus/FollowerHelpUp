#include "game/Falls.h"

#include "game/Acheron.h"
#include "game/HelpUpRing.h"
#include "game/Log.h"
#include "game/Party.h"
#include "game/PlayerFall.h"
#include "game/Settings.h"

#include <algorithm>
#include <mutex>
#include <optional>
#include <cmath>
#include <random>
#include <string>

namespace fhu::game
{

namespace
{

struct Fall
{
    std::uint32_t id{0};
    RE::ActorHandle actor;
    std::string name;
    FallClock clock;
    double lookedAt{0.0};
    float lastHealth{0.0f};
    bool holds{false};    // the no-recovery flag is ours
    bool limp{false};     // the Paralysis is ours
    bool stood{false};
    int pushedBack{0};
    double began{0.0};
    float pool{0.0f};     // the health they kneel with, by the damage taken since; none left, red    // times put back on their knees after something stood them    // raised: over at the next step, whatever stage it was
    bool spared{false};   // out of time, and may not die
    double killedAt{-1.0};
    double calmSince{-1.0}; // the fight first seen over
};
std::vector<Fall> g_falls;

// Health taken off someone just now, by our wounds.
struct Taken
{
    std::uint32_t id{0};
    RE::ActorHandle actor;
    std::string key;
    float amount{0.0f};
};
std::vector<Taken> g_taken;

Wounds g_wounds;

// Ultimo Aliento: one kneeling and not helped drags themself toward the
// player and away from the foes. The look decides where to; each frame the
// character controller is pushed that way, so that walls and slopes hold
// as for one walking. Its own lock: the frame comes without the state lock.
struct Crawl
{
    RE::ActorHandle actor;
    float dx{0.0f}, dy{0.0f}; // a unit vector on the ground
};
std::mutex g_crawlLock;
std::vector<Crawl> g_crawls;
constexpr float kCrawlSpeed = 55.0f;   // game units a second: a slow drag
constexpr float kCrawlNear = 220.0f;   // by the player this near, they stay
constexpr float kFoesWithin = 1400.0f;

// Where one kneeling should drag themself: toward the player, pushed away
// from the foes near them. Nothing when there is nowhere to go.
std::optional<std::pair<float, float>> CrawlWay(RE::Actor *actor)
{
    auto *player = RE::PlayerCharacter::GetSingleton();
    if (!player)
        return std::nullopt;
    const RE::NiPoint3 at = actor->GetPosition();
    const RE::NiPoint3 me = player->GetPosition();
    float tx = me.x - at.x, ty = me.y - at.y;
    const float toMe = std::sqrt(tx * tx + ty * ty);
    float x = 0.0f, y = 0.0f;
    if (toMe > kCrawlNear)
        x = tx / toMe, y = ty / toMe;
    bool foes = false;
    if (auto *lists = RE::ProcessLists::GetSingleton())
        lists->ForEachHighActor([&](RE::Actor *other) {
            if (!other || other == actor || other->IsDead() || !other->IsInCombat() || !other->IsHostileToActor(player))
                return RE::BSContainer::ForEachResult::kContinue;
            const RE::NiPoint3 o = other->GetPosition();
            const float ox = at.x - o.x, oy = at.y - o.y, d = std::sqrt(ox * ox + oy * oy);
            if (d > 1.0f && d < kFoesWithin)
            {
                // The nearer, the harder away.
                const float push = 1.6f * (1.0f - d / kFoesWithin);
                x += ox / d * push, y += oy / d * push;
                foes = true;
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
    // With no foe about, only far from the player is there reason to drag.
    if (!foes && toMe <= kCrawlNear * 2.0f)
        return std::nullopt;
    const float len = std::sqrt(x * x + y * y);
    if (len < 0.15f)
        return std::nullopt;
    return std::pair{x / len, y / len};
}

void SetCrawls(std::vector<Crawl> crawls)
{
    std::vector<Crawl> stopped;
    {
        std::lock_guard lock(g_crawlLock);
        // Those who no longer crawl are stopped where they are.
        for (const Crawl &old : g_crawls)
            if (std::ranges::none_of(crawls, [&](const Crawl &c) { return c.actor == old.actor; }))
                stopped.push_back(old);
        g_crawls = std::move(crawls);
    }
    for (const Crawl &one : stopped)
        if (const auto actor = one.actor.get())
            if (auto *body = actor->GetCharController())
                body->SetLinearVelocityImpl(RE::hkVector4{0.0f, 0.0f, 0.0f, 0.0f});
}
// The first look at a game just loaded: whoever is down fell before it, and
// neither pays nor is rolled for again.
bool g_firstLook = true;

// After this long with no fight, the fight is over.
constexpr double kCalmFor = 3.0;

float Roll()
{
    static std::mt19937 engine{std::random_device{}()};
    return std::uniform_real_distribution<float>(0.0f, 100.0f)(engine);
}

float HealthOf(RE::Actor *actor)
{
    auto *owner = actor->AsActorValueOwner();
    return owner ? owner->GetActorValue(RE::ActorValue::kHealth) : 0.0f;
}

float FullHealthOf(RE::Actor *actor)
{
    auto *owner = actor->AsActorValueOwner();
    return owner ? owner->GetPermanentActorValue(RE::ActorValue::kHealth) : 0.0f;
}

void Say(const std::string &text)
{
    RE::SendHUDMessage::ShowHUDMessage(text.c_str());
}

Fall *Find(std::uint32_t id)
{
    const auto at = std::ranges::find(g_falls, id, &Fall::id);
    return at == g_falls.end() ? nullptr : &*at;
}

void Hold(Fall &fall, RE::Actor *actor)
{
    auto &flags = actor->GetActorRuntimeData().boolFlags;
    if (!flags.all(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery))
    {
        flags.set(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
        fall.holds = true;
    }
    if (fall.clock.stage != FallStage::Red || fall.limp || !CurrentSettings().ragdoll)
        return;
    auto *owner = actor->AsActorValueOwner();
    auto *process = actor->GetActorRuntimeData().currentProcess;
    // Somebody else's paralysis on them: theirs to end, and enough for now.
    if (!owner || !process || !actor->Is3DLoaded() || owner->GetActorValue(RE::ActorValue::kParalysis) > 0.0f)
        return;
    owner->SetActorValue(RE::ActorValue::kParalysis, 1.0f);
    fall.limp = true;
    process->KnockExplosion(actor, actor->GetPosition(), 0.1f);
    log::info("fall: {} goes limp", NameAndId(actor));
}

void Release(Fall &fall, RE::Actor *actor)
{
    if (!actor)
        return;
    if (fall.limp)
        if (auto *owner = actor->AsActorValueOwner())
            owner->SetActorValue(RE::ActorValue::kParalysis, 0.0f);
    if (fall.holds)
        actor->GetActorRuntimeData().boolFlags.reset(RE::Actor::BOOL_FLAGS::kNoBleedoutRecovery);
    fall.limp = fall.holds = false;
}

// The health the wounds take, brought to what it should be now.
void TakeHealth(RE::Actor *actor, const std::string &key)
{
    auto *owner = actor->AsActorValueOwner();
    if (!owner)
        return;
    const std::uint32_t id = actor->GetFormID();
    auto at = std::ranges::find(g_taken, id, &Taken::id);
    const float had = at == g_taken.end() ? 0.0f : at->amount;
    const float want = std::round(g_wounds.Total(key, FullHealthOf(actor), CurrentSettings()));
    if (std::abs(want - had) < 0.5f)
        return;
    owner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth, had - want);
    // Ours to give and take: no healing of theirs.
    if (Fall *fall = Find(id))
        fall->lastHealth += had - want;
    log::info("wounds: {} has {:.0f} less maximum health (was {:.0f}), {} wound(s)", NameAndId(actor), want, had,
              g_wounds.Count(key));
    if (at != g_taken.end())
        at->amount = want;
    else
        g_taken.push_back({id, actor->GetHandle(), key, want});
    std::erase_if(g_taken, [](const Taken &t) { return t.amount <= 0.0f; });
}

void GiveAllHealthBack()
{
    for (const Taken &one : g_taken)
        if (const auto actor = one.actor.get(); actor && !actor->IsDead())
            if (auto *owner = actor->AsActorValueOwner())
                owner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kHealth, one.amount);
    g_taken.clear();
}

void Kill(Fall &fall, RE::Actor *actor, double now)
{
    // Once as a death in a fight; still alive a second later, outright.
    if (fall.killedAt < 0.0)
    {
        fall.killedAt = now;
        Release(fall, actor);
        log::info("fall: {} dies -- nobody came in time", NameAndId(actor));
        Say(fmt::format("{} ha muerto", fall.name));
        actor->KillImpl(nullptr, 0.0f, true, true);
    }
    else if (now - fall.killedAt >= 1.0)
    {
        log::warn("fall: {} still alive after the kill -- killed outright", NameAndId(actor));
        fall.killedAt = now;
        actor->KillImmediate();
    }
}

void LetEveryoneGo(const char *why)
{
    if (g_falls.empty())
        return;
    log::info("fall: {} let go: {}", g_falls.size(), why);
    for (Fall &fall : g_falls)
    {
        Release(fall, fall.actor.get().get());
        UndressHelpUpRing(fall.id);
    }
    g_falls.clear();
}

void BeginFor(RE::Actor *actor, const Who &who, double now)
{
    const Settings &settings = CurrentSettings();
    Fall fall;
    fall.id = actor->GetFormID();
    fall.actor = actor->GetHandle();
    fall.name = who.name;
    fall.lookedAt = now;
    const int wounds = g_wounds.Count(who.key);
    const float roll = Roll();
    const bool red = !g_firstLook && Faints(wounds, roll, settings);
    fall.clock = BeginFall(red ? FallStage::Red : FallStage::Gold, settings);
    if (!g_firstLook)
        g_wounds.Add(who.key, who.name, GameHours(), settings);
    TakeHealth(actor, who.key);
    // Down with some health of their own, counted by us: the engine's own
    // stays at nothing, or it would call them up. Struck to nothing, red.
    fall.pool = FullHealthOf(actor) * settings.downHealthPercent / 100.0f;
    fall.began = now;
    fall.lastHealth = HealthOf(actor);
    log::info("fall: {} is down, {} ({} wound(s) before it: {:.0f}% to be red, rolled {:.0f}){}{}", NameAndId(actor),
              red ? "RED" : "gold", wounds, FaintChance(wounds, settings), roll,
              g_firstLook ? "; down since before the load" : "", actor->IsEssential() ? "; essential, will not die" : "");
    if (red)
        Say(fmt::format("{} ha quedado inconsciente", fall.name));
    ShowHelpUpRing(actor);
    g_falls.push_back(std::move(fall));
}

// One look at one of them. True when their fall is over.
bool StepOne(Fall &fall, const FallsLook &look)
{
    const Settings &settings = CurrentSettings();
    const auto held = fall.actor.get();
    RE::Actor *actor = held.get();
    if (!actor || actor->IsDead())
        return true;
    const double seconds = (std::max)(0.0, look.now - fall.lookedAt);
    fall.lookedAt = look.now;
    if (fall.killedAt >= 0.0)
    {
        Kill(fall, actor, look.now);
        return false;
    }
    // Stood by something else (water, a stagger, another mod): back on the
    // knees, as long as that cannot kill them -- an essential or protected
    // one goes into bleedout at no health. Three times, then it is let be.
    if (!fall.stood && !look.bleeding(actor) && actor->Is3DLoaded() && fall.pushedBack < 3 &&
        look.now - fall.began > 1.5 &&
        (actor->IsEssential() || actor->IsProtected()))
        if (auto *owner = actor->AsActorValueOwner())
        {
            ++fall.pushedBack;
            log::info("fall: {} stood up by itself -- put back down ({} of 3)", NameAndId(actor), fall.pushedBack);
            owner->DamageActorValue(RE::ActorValue::kHealth, owner->GetActorValue(RE::ActorValue::kHealth) + 1.0f);
            return false;
        }
    // On their feet: raised, or stood up by something else.
    if (fall.stood || !look.bleeding(actor))
    {
        Release(fall, actor);
        log::info("fall: {} is up", NameAndId(actor));
        FinishHelpUpRing(fall.id);
        return true;
    }
    const bool here = actor->Is3DLoaded();
    const float health = HealthOf(actor);
    const bool healed = here && WasHealed(fall.lastHealth, health, FullHealthOf(actor));
    if (health < fall.lastHealth)
        fall.pool -= fall.lastHealth - health;
    fall.lastHealth = health;
    if (healed && look.raise(actor))
    {
        log::info("fall: {} was healed, and stands", NameAndId(actor));
        FinishHelpUpRing(fall.id);
        return true;
    }

    // Struck down to nothing while kneeling: unconscious.
    if (fall.clock.stage == FallStage::Gold && here && fall.pool <= 0.0f && !fall.spared)
    {
        fall.clock = BeginFall(FallStage::Red, settings);
        log::info("fall: {} was struck down again -- RED", NameAndId(actor));
        Say(fmt::format("{} ha quedado inconsciente", fall.name));
    }
    const bool attended = look.attended(fall.id);
    fall.calmSince = look.partyFighting ? -1.0 : fall.calmSince < 0.0 ? look.now : fall.calmSince;
    const bool calm = fall.calmSince >= 0.0 && look.now - fall.calmSince >= kCalmFor;
    // The fight over: a gold one gets up, and so does one who may not die.
    // Whoever may die still needs somebody.
    if (calm && !attended &&
        ((settings.standAfterFight && fall.clock.stage == FallStage::Gold) || fall.spared || !settings.followersDie) &&
        look.raise(actor))
    {
        log::info("fall: the fight is over, {} stands", NameAndId(actor));
        FinishHelpUpRing(fall.id);
        return true;
    }
    if (!fall.spared)
        switch (StepFall(fall.clock, seconds, attended, settings))
        {
        case FallEvent::TurnedRed:
            log::info("fall: nobody came to {} -- RED now", NameAndId(actor));
            Say(fmt::format("{} ha quedado inconsciente", fall.name));
            break;
        case FallEvent::Expired:
            if (!here)
                return false; // out of the loaded world: as soon as they are back in it
            if (settings.followersDie && !actor->IsEssential())
            {
                Kill(fall, actor, look.now);
                return false;
            }
            fall.spared = true;
            log::info("fall: out of time, but {} may not die -- lies there until helped or the fight is over",
                      NameAndId(actor));
            break;
        case FallEvent::None:
            break;
        }
    if (here)
        Hold(fall, actor);
    ShowHelpUpRing(actor);
    const double whole = StageSeconds(fall.clock.stage, settings);
    DressHelpUpRing(fall.id, fall.clock.stage == FallStage::Red, static_cast<float>(fall.clock.left),
                    static_cast<float>(whole), attended || fall.spared, attended);
    return false;
}

} // namespace

bool OtherDeathTimer()
{
    static const bool loaded = REX::W32::GetModuleHandleW(L"DeathTimer.dll") != nullptr;
    return loaded;
}

bool FallsOn()
{
    return CurrentSettings().enabled && CurrentSettings().downStages && !OtherDeathTimer();
}

double GameHours()
{
    const auto *calendar = RE::Calendar::GetSingleton();
    return calendar ? static_cast<double>(calendar->GetDaysPassed()) * 24.0 : 0.0;
}

Wounds &CurrentWounds()
{
    return g_wounds;
}

void StepFalls(const FallsLook &look, const std::vector<RE::Actor *> &followers)
{
    // Once a game, what the stages are doing and why: the log tells.
    static int told = -1;
    const int now = FallsOn() ? 1 : 0;
    if (now != told)
    {
        told = now;
        const Settings &s = CurrentSettings();
        log::info("falls: the two stages are {}{}{}", now ? "ON" : "OFF", !s.downStages ? " (switched off in the menu)" : "",
                  OtherDeathTimer() ? " (Death Timer is loaded)" : "");
        if (OtherPlayerFall())
            Say("Último Aliento: desinstala Player Self Revive para usar los aros en tu caída");
    }
    if (!FallsOn())
    {
        LetEveryoneGo("the stages are off");
        GiveAllHealthBack();
        return;
    }
    if (g_wounds.Expire(GameHours()))
        log::info("wounds: some have healed");
    for (RE::Actor *actor : followers)
    {
        if (!actor || actor->IsDead() || !actor->Is3DLoaded())
            continue;
        const Who who = WhoIs(actor);
        // Acheron's defeated are Acheron's: its rules, its end.
        if (!InFall(actor->GetFormID()) && look.bleeding(actor) && !AcheronDefeated(actor))
            BeginFor(actor, who, look.now);
        else
            TakeHealth(actor, who.key);
    }
    g_firstLook = false;
    // Who drags themself, and where: gold, here, not helped, a way to go.
    std::vector<Crawl> crawls;
    if (CurrentSettings().crawlAway)
        for (const Fall &fall : g_falls)
            if (const auto actor = fall.actor.get(); actor && !actor->IsDead() && actor->Is3DLoaded() &&
                fall.clock.stage == FallStage::Gold && !fall.stood && fall.killedAt < 0.0 &&
                !look.attended(fall.id) && !Helping(fall.id))
                if (const auto way = CrawlWay(actor.get()))
                    crawls.push_back({fall.actor, way->first, way->second});
    SetCrawls(std::move(crawls));
    // Stepped first and taken off after: a raise looks into the list.
    std::vector<std::uint32_t> over;
    for (Fall &fall : g_falls)
    {
        if (!StepOne(fall, look))
            continue;
        over.push_back(fall.id);
        const auto actor = fall.actor.get();
        if (actor && !actor->IsDead())
            continue;
        UndressHelpUpRing(fall.id);
        if (actor)
            g_wounds.Forget(WhoIs(actor.get()).key);
    }
    std::erase_if(g_falls, [&](const Fall &fall) { return std::ranges::find(over, fall.id) != over.end(); });
    // Healed or forgotten while away from the party: given back there too.
    for (std::size_t i = g_taken.size(); i-- > 0;)
    {
        const auto actor = g_taken[i].actor.get();
        if (!actor || actor->IsDead())
            g_taken.erase(g_taken.begin() + static_cast<std::ptrdiff_t>(i));
        else if (g_wounds.Count(g_taken[i].key) == 0)
            TakeHealth(actor.get(), std::string{g_taken[i].key});
    }
}

bool InFall(std::uint32_t id)
{
    return Find(id) != nullptr;
}

bool Unconscious(std::uint32_t id)
{
    const Fall *fall = Find(id);
    return fall && !fall->stood && fall->clock.stage == FallStage::Red;
}

void LetFallGo(RE::Actor *actor)
{
    if (Fall *fall = actor ? Find(actor->GetFormID()) : nullptr)
        Release(*fall, actor);
}

void NoteFallStood(std::uint32_t id)
{
    if (Fall *fall = Find(id))
        fall->stood = true;
}

bool FallsBusy()
{
    return !g_falls.empty() || !g_taken.empty() || !g_wounds.Empty();
}

void FallsBeforeSave()
{
    SetCrawls({});
    // The health first, while they are still held down: given back to one let
    // go already, it could stand them up.
    GiveAllHealthBack();
    for (Fall &fall : g_falls)
        Release(fall, fall.actor.get().get());
}

void CrawlFrame()
{
    std::lock_guard lock(g_crawlLock);
    for (const Crawl &one : g_crawls)
    {
        const auto actor = one.actor.get();
        auto *body = actor ? actor->GetCharController() : nullptr;
        if (!body || actor->IsDead())
            continue;
        // Facing the way, and moving at a drag; the fall of gravity is the game's.
        actor->SetHeading(std::atan2(one.dx, one.dy));
        RE::hkVector4 now;
        body->GetLinearVelocityImpl(now);
        alignas(16) float parts[4];
        _mm_store_ps(parts, now.quad);
        const float up = parts[2];
        // Havok's units are the game's / 69.99.
        constexpr float kHavok = 1.0f / 69.99f;
        body->SetLinearVelocityImpl(
            RE::hkVector4{one.dx * kCrawlSpeed * kHavok, one.dy * kCrawlSpeed * kHavok, up, 0.0f});
    }
}

void ResetFalls()
{
    SetCrawls({});
    g_falls.clear();
    g_taken.clear();
    g_wounds.Clear();
    g_firstLook = true;
}

} // namespace fhu::game
