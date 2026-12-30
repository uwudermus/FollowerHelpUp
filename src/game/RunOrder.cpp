#include "game/RunOrder.h"
#include "game/PlayerFall.h"

#include "game/Addresses.h"
#include "game/Log.h"
#include "game/OwnIds.h"
#include "game/Party.h"
#include "game/PlayerDown.h"
#include "game/RunMode.h"

#include <algorithm>
#include <atomic>
#include <string>
#include <vector>

namespace fhu::game
{
namespace
{

// Skyrim.esm's DefaultFollowPlayerRun: Follow template (00019B2C), target
// the player (a single reference, 00000014), radii 128 and 512, Run. Read
// from the file 2026-12-15.
constexpr RE::FormID kSourcePackage = 0x0004B040;
constexpr RE::FormID kFollowTemplate = 0x00019B2C;
constexpr float kSourceNear = 128.0f;
constexpr float kSourceFar = 512.0f;
// Ours: close enough that where the follow stops is inside the reach (200).
constexpr float kNear = 64.0f;
constexpr float kFar = 128.0f;

// Our packages' ids: a range of our own (game/OwnIds.h).
IdRange g_ids{kFirstPackageId, kLastPackageId};

// Making a package failed once it was begun: none is tried again until the
// game is closed, whoever the helper. What failed lies in Skyrim.esm's
// package as another mod left it, or in the engine, and does not change
// within a session; each try would leave one more unfinished package in
// memory. Read by the menu's page too (RunOrderSourceTrouble).
std::atomic<bool> g_cannotMake{false};

// One package per helper, made the first time they are ordered and kept for
// the session; its condition's parameter is the helper while the order
// stands and null otherwise.
struct Made
{
    std::uint32_t helperId{0};
    RE::TESPackage *package{nullptr};
    RE::TESConditionItem *condition{nullptr};
};
std::vector<Made> g_made;

struct Standing
{
    std::uint32_t helperId{0};
    RE::ActorHandle helper;
    RE::TESPackage *package{nullptr};
    bool saidNowhere{false}; // "no array to put it back in" said already
    bool taken{false};       // seen running our package at some look
    double untaken{0.0};     // seconds looked at and not running it, knocked down not counted
    double lastLook{-1.0};
};

std::vector<Standing> g_standing;

// Who ran under an order with their combat AI off, until
// it is seen on again.
std::vector<RE::ActorHandle> g_muted;

// Helpers no order is given to until a load: the package could not be made
// for them.
std::vector<std::uint32_t> g_refused;
// Helpers with no alias array to put the order in, said once each until a
// load, and asked again each run: a follower's alias may be filled later.
std::vector<std::uint32_t> g_saidNoArray;
// Helpers whose order was never taken (LookAtRunOrders): none again until
// the player is up.
std::vector<std::uint32_t> g_notTaken;

// How long an order may stand without the helper ever running our package.
constexpr double kNotTakenSeconds = 3.0;

bool Contains(const std::vector<std::uint32_t> &ids, std::uint32_t id)
{
    return std::ranges::find(ids, id) != ids.end();
}

// Said once each, until a load.
void SayNoArray(RE::Actor *helper, const std::string &what)
{
    if (Contains(g_saidNoArray, helper->GetFormID()))
        return;
    g_saidNoArray.push_back(helper->GetFormID());
    log::info("order: {} {} -- no order (asked again on each run, said once)", NameAndId(helper), what);
}

RE::TESPackage *CreatePackage()
{
    using func_t = RE::TESPackage *(*)(RE::PACKAGE_TYPE);
    static REL::Relocation<func_t> func{addr::kCreatePackage};
    return func(RE::PACKAGE_TYPE::kPackage);
}

// The input `index` of a copied package, as its data object.
std::byte *Input(RE::TESCustomPackageData *data, std::uint16_t index)
{
    if (!data || !data->data.data || index >= data->data.dataSize)
        return nullptr;
    return reinterpret_cast<std::byte *>(data->data.data[index]);
}

float *FloatOf(std::byte *input)
{
    return input ? reinterpret_cast<float *>(input + 0x10) : nullptr;
}

// The package for `helper`, made now if they have none.
Made *PackageFor(RE::Actor *helper)
{
    const std::uint32_t id = helper->GetFormID();
    if (const auto found = std::ranges::find(g_made, id, &Made::helperId); found != g_made.end())
        return &*found;
    if (g_cannotMake.load())
        return nullptr;

    auto *source = RE::TESForm::LookupByID<RE::TESPackage>(kSourcePackage);
    auto *sourceData = source ? skyrim_cast<RE::TESCustomPackageData *>(source->data) : nullptr;
    if (!sourceData || !sourceData->templateParent || sourceData->templateParent->GetFormID() != kFollowTemplate)
    {
        log::warn("order: Skyrim.esm's DefaultFollowPlayerRun ({:08X}) is not the package it should be -- no order",
                  kSourcePackage);
        return nullptr;
    }
    RE::TESPackage *package = CreatePackage();
    // From here on a failure is the last try of the session, and the
    // package left unfinished is moved off the loaded save's ids onto ours
    // (game/OwnIds.h), where no save's own object can meet it.
    const auto giveUp = [&package]() -> Made * {
        g_cannotMake = true;
        const bool moved = package && GiveOurId(package, g_ids);
        log::warn("order: no package is made again until the game is closed -- no order for anyone, the combat area "
                  "draws them over{}",
                  !package ? std::string{}
                           : fmt::format("; the unfinished one is left at {:08X}{}", package->GetFormID(),
                                         moved ? "" : ", the id the game gave it"));
        return nullptr;
    };
    auto *data = package ? skyrim_cast<RE::TESCustomPackageData *>(package->data) : nullptr;
    if (!data)
    {
        log::warn("order: the engine made no package (or one without data) -- no order");
        return giveUp();
    }
    // The engine's own copy: the inputs made anew and given the source's
    // values, the template link, its name map, the procedure tree.
    package->data->Copy(source->data, package);
    if (data->data.dataSize != sourceData->data.dataSize || data->templateParent != sourceData->templateParent ||
        !data->nameMap)
    {
        log::warn("order: the copy of {:08X} is incomplete ({} of {} inputs, template {}, name map {}) -- no order",
                  kSourcePackage, data->data.dataSize, sourceData->data.dataSize,
                  data->templateParent == sourceData->templateParent ? "same" : "OTHER",
                  data->nameMap ? "present" : "ABSENT");
        return giveUp();
    }

    // The source's own flags (its preferred speed, Run; weapons drawn; no
    // combat alert), and the one that matters: the combat AI cannot take
    // the helper back for the fight while the package passes.
    package->packData.packFlags = source->packData.packFlags;
    package->packData.packFlags.set(RE::PACKAGE_DATA::GeneralFlag::kIgnoreCombat);
    package->packData.interruptOverrideType = static_cast<RE::PACK_INTERRUPT_TARGET>(0);
    package->packData.maxSpeed = RE::PACKAGE_DATA::PreferredSpeed::kRun;
    package->packData.foBehaviorFlags = RE::PACKAGE_DATA::InterruptFlag::kNone;
    package->packData.packageSpecificFlags = 0;
    package->combatStyle = nullptr;
    package->ownerQuest = nullptr;

    // The follow radii: inputs 1 and 2 of the source, in the file's order
    // (target, two floats, three bools). Taken only when both read as the
    // file's numbers, then written and read back.
    constexpr std::uint16_t nearAt = 1, farAt = 2;
    float *nearValue = data->data.dataSize > farAt ? FloatOf(Input(data, nearAt)) : nullptr;
    float *farValue = data->data.dataSize > farAt ? FloatOf(Input(data, farAt)) : nullptr;
    if (!nearValue || !farValue || *nearValue != kSourceNear || *farValue != kSourceFar)
    {
        log::warn("order: inputs 1 and 2 of the copy are not the follow radii {:.0f} and {:.0f} -- no order",
                  kSourceNear, kSourceFar);
        return giveUp();
    }
    *nearValue = kNear;
    *farValue = kFar;
    const float nearNow = *nearValue;
    const float farNow = *farValue;

    // GetIsReference(<the helper>) == 1 on the one running it: a pointer
    // compare in the engine, false for everyone while the parameter is null.
    auto *condition = new RE::TESConditionItem();
    condition->next = nullptr;
    condition->data.functionData.function = RE::FUNCTION_DATA::FunctionID::kGetIsReference;
    condition->data.functionData.params[0] = nullptr;
    condition->data.functionData.params[1] = nullptr;
    condition->data.comparisonValue.f = 1.0f;
    condition->data.flags.opCode = RE::CONDITION_ITEM_DATA::OpCode::kEqualTo;
    condition->data.object = RE::CONDITIONITEMOBJECT::kSelf;
    package->packConditions.head = condition;

    if (!GiveOurId(package, g_ids))
    {
        log::warn("order: no free id for the package (it is left at {:08X}) -- no order for anyone until the game "
                  "is closed, the combat area draws them over",
                  package->GetFormID());
        g_cannotMake = true;
        return nullptr;
    }
    log::info("order: package {:08X} made for {} -- copy of {:08X}, {} inputs, radii {:.0f}/{:.0f} (inputs {}, {}), "
              "flags {:08X}",
              package->GetFormID(), NameAndId(helper), kSourcePackage, data->data.dataSize, nearNow, farNow, nearAt,
              farAt, package->packData.packFlags.underlying());
    g_made.push_back({id, package, condition});
    return &g_made.back();
}

using Packages = RE::BSTArray<RE::TESPackage *>;

// Their alias package arrays, as the engine keeps them on the actor. The
// arrays are the engine's: changed under the extra data's write lock only.
template <class Each> void ForEachArray(RE::ExtraAliasInstanceArray &extra, Each each)
{
    for (const RE::BGSRefAliasInstanceData *instance : extra.aliases)
        if (instance && instance->instancedPackages)
            each(*instance, *const_cast<Packages *>(instance->instancedPackages));
}

std::string NameOfArray(const RE::BGSRefAliasInstanceData &instance)
{
    return fmt::format("{:08X} alias {}", instance.quest ? instance.quest->GetFormID() : 0u,
                       instance.alias ? instance.alias->aliasID : 0u);
}

// Every array of theirs, for the log: whose, how long, and which holds the
// package they run now.
std::string Arrays(RE::ExtraAliasInstanceArray &extra, const RE::TESPackage *running)
{
    std::string said;
    ForEachArray(extra, [&](const RE::BGSRefAliasInstanceData &instance, Packages &packages) {
        const bool holds = running && std::ranges::find(packages, running) != packages.end();
        said += fmt::format("{}[{}: {} entries{}]", said.empty() ? "" : " ", NameOfArray(instance), packages.size(),
                            holds ? ", holds the running package" : "");
    });
    return said.empty() ? std::string{"none"} : said;
}

// Out of every array of theirs, wherever it went. Under the lock.
int TakeOutLocked(RE::ExtraAliasInstanceArray &extra, const RE::TESPackage *package)
{
    int taken = 0;
    ForEachArray(extra, [&](const RE::BGSRefAliasInstanceData &, Packages &packages) {
        for (auto it = packages.begin(); it != packages.end();)
            if (*it == package)
            {
                it = packages.erase(it);
                ++taken;
            }
            else
                ++it;
    });
    return taken;
}

int TakeOut(RE::Actor *actor, const RE::TESPackage *package)
{
    auto *extra = actor ? actor->extraList.GetByType<RE::ExtraAliasInstanceArray>() : nullptr;
    if (!extra)
        return 0;
    RE::BSWriteLockGuard guard{extra->lock};
    return TakeOutLocked(*extra, package);
}

// First in the array holding the package they run now, or else the
// fullest; with `everywhere`, first in every array. Under the lock. What
// was done, for the log; empty when there was nowhere to put it.
std::string PutFirst(RE::ExtraAliasInstanceArray &extra, RE::TESPackage *package, const RE::TESPackage *running,
                     bool everywhere)
{
    TakeOutLocked(extra, package);
    Packages *chosen = nullptr;
    bool chosenHolds = false;
    std::string name;
    int put = 0;
    ForEachArray(extra, [&](const RE::BGSRefAliasInstanceData &instance, Packages &packages) {
        if (everywhere)
        {
            packages.insert(packages.begin(), package);
            ++put;
            return;
        }
        const bool holds = running && std::ranges::find(packages, running) != packages.end();
        if (holds && !chosenHolds)
        {
            chosen = &packages;
            chosenHolds = true;
            name = NameOfArray(instance) + ", holds the running package";
        }
        else if (!chosenHolds && (!chosen || packages.size() > chosen->size()))
        {
            chosen = &packages;
            name = NameOfArray(instance) + ", the fullest";
        }
    });
    if (everywhere)
        return put ? fmt::format("all {} arrays", put) : std::string{};
    if (!chosen)
        return {};
    chosen->insert(chosen->begin(), package);
    return name;
}

std::string RunningOf(RE::Actor *actor)
{
    const RE::TESPackage *running = actor ? actor->GetCurrentPackage() : nullptr;
    return running ? fmt::format("{:08X}", running->GetFormID()) : std::string{"none"};
}

void End(Standing &standing, const char *why)
{
    const auto helper = standing.helper.get();
    const auto made = std::ranges::find(g_made, standing.helperId, &Made::helperId);
    if (made != g_made.end() && made->condition)
        made->condition->data.functionData.params[0] = nullptr;
    const int taken = standing.package ? TakeOut(helper.get(), standing.package) : 0;
    if (helper)
        helper->EvaluatePackage(true, false);
    log::info("order: {} let go ({}) -- taken out of {} array(s), now running {}",
              helper ? NameAndId(helper.get()) : fmt::format("{:08X}", standing.helperId), why, taken,
              RunningOf(helper.get()));
    // Nothing of ours may reach a save: the package should be gone from
    // what they run now. Not seen so far; said loudly if it ever is, and
    // asked once more with their AI reset -- on this path alone, which no
    // play has taken yet.
    if (helper && standing.package && helper->GetCurrentPackage() == standing.package)
    {
        log::warn("order: {} still runs our package {:08X} after it was taken back ({}) -- asked again, with their "
                  "AI reset",
                  NameAndId(helper.get()), standing.package->GetFormID(), why);
        helper->EvaluatePackage(true, true);
        if (helper->GetCurrentPackage() == standing.package)
            log::warn("order: {} STILL runs our package {:08X} after the reset", NameAndId(helper.get()),
                      standing.package->GetFormID());
        else
            log::info("order: {} left our package after the reset, now running {}", NameAndId(helper.get()),
                      RunningOf(helper.get()));
    }
}

// Whether the package is in any of the helper's alias arrays. Under the lock.
bool HoldsLocked(RE::ExtraAliasInstanceArray &extra, const RE::TESPackage *package)
{
    bool holds = false;
    ForEachArray(extra, [&](const RE::BGSRefAliasInstanceData &, Packages &packages) {
        holds = holds || std::ranges::find(packages, package) != packages.end();
    });
    return holds;
}

// An order standing whose package is gone from every array of theirs (a
// quest refilled its alias): put first again, once it is seen missing.
void PutBackIfGone(RE::Actor *helper, Standing &standing)
{
    if (!standing.package)
        return;
    auto *extra = helper->extraList.GetByType<RE::ExtraAliasInstanceArray>();
    if (!extra)
        return;
    std::string where;
    {
        RE::BSWriteLockGuard guard{extra->lock};
        if (HoldsLocked(*extra, standing.package))
            return;
        where = PutFirst(*extra, standing.package, helper->GetCurrentPackage(), false);
    }
    // Nowhere to put it: said once, not on every step.
    if (where.empty())
    {
        if (!standing.saidNowhere)
            log::info("order: {} -- our package is gone from their arrays and there is no array to put it back in",
                      NameAndId(helper));
        standing.saidNowhere = true;
        return;
    }
    helper->EvaluatePackage(true, false);
    log::info("order: {} -- our package was gone from their arrays; put back first in {}, running {} now",
              NameAndId(helper), where, RunningOf(helper));
}

// The package's layout and the engine's calls behind the order were read on
// 1.6.1170; on 1.5.97 the call that makes it is the same (Follower Tactics'
// notes), and PackageFor checks each part of what it made before it is used.
// On an older SE and on VR no order is given, and a follower helps only
// someone they already stand by, as in 0.3.0. Said once.
bool OrdersHere()
{
    static const bool here = [] {
        if (REL::Module::IsVR() || (!REL::Module::IsAE() && !ReadHere()))
        {
            log::info("order: not on this version of the game (not read on it) -- no order to run to the "
                      "fallen player; a follower helps only someone they already stand by");
            return false;
        }
        return true;
    }();
    if (!here)
        return false;
    // Shadow of Skyrim's script revives the player once two followers
    // both read out of combat, and starts their combat again: the order
    // takes them out of it on purpose. Not with it, then: the combat
    // area draws them over, as in 0.3.0. Asked of its plugin, not of its
    // quest (PlayerDown.h). Ultimo Aliento: while the player is down by our
    // own fall Shadow of Skyrim knows nothing of it, and the order is free.
    if (ShadowOfSkyrimLoaded() && !PlayerDownByUs())
    {
        static bool said = false;
        if (!said)
            log::info("order: Shadow of Skyrim is installed -- no order to run to the player it has down (its revive "
                      "reads the followers' combat); the combat area draws them over");
        said = true;
        return false;
    }
    return true;
}

} // namespace

// Why no order now; null when it may be given. Where ReadHere() it is
// given whenever it is asked for, but to one who runs by the runner style.
// Elsewhere it takes its helper out of the fight, and with every helper out
// of it the enemies had nobody to fight (seen in play 2026-12-18): so one
// helper at a time there, and only while another of the party fights on.
static const char *WhyNoOrderNow(RE::Actor *helper, bool noArea)
{
    // Where the order leaves them in combat (ReadHere) the enemies keep
    // whom they fight: no such rule then (played 2026-12-20). The runner
    // style needs none but where no area could be put on them.
    if (RunModeOf(helper) == RunMode::RunnerStyle && !noArea)
        return "they run by the runner style, under the combat area";
    if (ReadHere())
        return nullptr;
    const std::uint32_t id = helper->GetFormID();
    if (std::ranges::any_of(g_standing, [id](const Standing &s) { return s.helperId != id; }))
        return "another follower is under it already -- one at a time";
    for (RE::Actor *other : PartyNearby())
    {
        if (!other || other == helper || other->IsPlayerRef() || other->IsDead() || !other->Is3DLoaded())
            continue;
        const auto *state = other->AsActorState();
        if (state && state->IsBleedingOut())
            continue;
        if (other->IsInCombat())
            return nullptr;
    }
    return "no other follower fights on -- it would leave the enemies nobody to fight";
}

bool OrderRunToPlayer(RE::Actor *helper, bool noArea)
{
    if (!helper || helper->IsPlayerRef() || !OrdersHere())
        return false;
    if (const auto standing = std::ranges::find(g_standing, helper->GetFormID(), &Standing::helperId);
        standing != g_standing.end())
    {
        PutBackIfGone(helper, *standing);
        return true;
    }
    if (Contains(g_refused, helper->GetFormID()) || Contains(g_notTaken, helper->GetFormID()))
        return false;
    if (const char *why = WhyNoOrderNow(helper, noArea))
    {
        log::info("order: none for {} now: {}", NameAndId(helper), why);
        return false;
    }
    Made *made = PackageFor(helper);
    if (!made)
    {
        g_refused.push_back(helper->GetFormID());
        return false;
    }
    auto *extra = helper->extraList.GetByType<RE::ExtraAliasInstanceArray>();
    if (!extra)
    {
        SayNoArray(helper, "fills no alias");
        return false;
    }
    RE::TESPackage *before = helper->GetCurrentPackage();
    std::string where, arrays;
    {
        RE::BSWriteLockGuard guard{extra->lock};
        arrays = Arrays(*extra, before);
        where = PutFirst(*extra, made->package, before, false);
    }
    if (where.empty())
    {
        SayNoArray(helper, fmt::format("has no alias package array ({})", arrays));
        return false;
    }
    made->condition->data.functionData.params[0] = helper;
    // Where the combat AI can be kept muted (ReadHere) they stay in combat.
    // Elsewhere out of the fight they are in, as in 0.4.0, so that the
    // package's IgnoreCombat has nothing to give back to the combat AI.
    const bool was = helper->IsInCombat();
    const bool stops = !ReadHere();
    if (stops)
        helper->StopCombat();
    const std::string stopped = stops ? fmt::format("; combat stopped (in combat {} -> {})", was, helper->IsInCombat())
                                      : fmt::format("; kept in combat, their combat AI muted (in combat {})", was);
    helper->EvaluatePackage(true, false);
    g_standing.push_back({made->helperId, helper->GetHandle(), made->package});
    log::info("order: {} runs to the player -- package {:08X} first in {}; running {} before, {} now{}",
              NameAndId(helper), made->package->GetFormID(), where,
              before ? fmt::format("{:08X}", before->GetFormID()) : std::string{"none"}, RunningOf(helper), stopped);
    // Not taken from the one array: the running package comes from
    // elsewhere in their walk. First in all of them, then; the condition
    // passes for this helper alone wherever it lies.
    if (helper->GetCurrentPackage() != made->package)
    {
        {
            RE::BSWriteLockGuard guard{extra->lock};
            where = PutFirst(*extra, made->package, nullptr, true);
        }
        helper->EvaluatePackage(true, false);
        log::info("order: {} did not take it -- now first in {}; running {} now", NameAndId(helper), where,
                  RunningOf(helper));
    }
    return true;
}

std::string RunOrderSourceTrouble()
{
    if (!RE::TESDataHandler::GetSingleton())
        return {};
    auto *source = RE::TESForm::LookupByID<RE::TESPackage>(kSourcePackage);
    auto *sourceData = source ? skyrim_cast<RE::TESCustomPackageData *>(source->data) : nullptr;
    if (!sourceData || !sourceData->templateParent || sourceData->templateParent->GetFormID() != kFollowTemplate)
        return "Another mod has changed the DefaultFollowPlayerRun package. Followers still come to help you, but "
               "may get stuck in crowds.";
    if (g_cannotMake.load())
        return "Followers can't be sent running to you (details in FollowerHelpUp.log). They still come to help you, "
               "but may get stuck in crowds.";
    return {};
}

bool RunOrdersAvailable()
{
    return OrdersHere() && !g_cannotMake.load();
}

bool UnderRunOrder(const RE::Actor *helper)
{
    return helper && std::ranges::any_of(g_standing, [id = helper->GetFormID()](const Standing &s) {
               return s.helperId == id;
           });
}

bool InFight(RE::Actor *actor)
{
    return actor && (actor->IsInCombat() || UnderRunOrder(actor));
}

void EndRunOrder(std::uint32_t helperId, const char *why)
{
    const auto found = std::ranges::find(g_standing, helperId, &Standing::helperId);
    if (found == g_standing.end())
        return;
    End(*found, why);
    g_standing.erase(found);
}

void RefuseRunOrderThisFall(std::uint32_t helperId, const char *why)
{
    const auto found = std::ranges::find(g_standing, helperId, &Standing::helperId);
    if (found == g_standing.end())
        return;
    End(*found, why);
    g_standing.erase(found);
    if (!Contains(g_notTaken, helperId))
        g_notTaken.push_back(helperId);
}

bool RunOrderOpenTo(std::uint32_t helperId)
{
    return !Contains(g_refused, helperId) && !Contains(g_notTaken, helperId);
}

bool CoversOnTheWay(const RE::Actor *helper)
{
    // Every run is cleared of dodge and block (KeepRunClear), by the area
    // alone too, so every runner is covered: with Fight With Me one fell on
    // the way to a follower (the user, 2026-12-20).
    return helper && !helper->IsPlayerRef();
}

void KeepOrderedOutOfCombat()
{
    // Nobody is left with their combat AI off once the order is
    // over. The engine turns it on as our package goes; seen to here if not.
    std::erase_if(g_muted, [](const RE::ActorHandle &handle) {
        const auto helper = handle.get();
        if (!helper)
            return true;
        if (UnderRunOrder(helper.get()))
            return false;
        if (UnmuteIfLeft(helper.get()))
        {
            log::warn("order: {}'s combat AI was still off after the order -- turned on again", NameAndId(helper.get()));
            return true;
        }
        const auto *process = helper->GetActorRuntimeData().currentProcess;
        return !process || !process->ignoringCombat;
    });
    if (g_standing.empty())
        return;
    // Counted, not logged: the line that lets them go says how many times.
    for (Standing &standing : g_standing)
    {
        const auto helper = standing.helper.get();
        if (ReadHere())
        {
            // Only while ours is what they run: another package may want them
            // to fight.
            if (!helper || helper->GetCurrentPackage() != standing.package)
                continue;
            KeepMuted(helper.get());
            if (std::ranges::find(g_muted, standing.helper) == g_muted.end())
                g_muted.push_back(standing.helper);
            continue;
        }
        if (!helper || !helper->IsInCombat())
            continue;
        helper->StopCombat();
    }
}

void EndAllRunOrders(const char *why)
{
    for (Standing &standing : g_standing)
        End(standing, why);
    g_standing.clear();
}

std::vector<std::uint32_t> LookAtRunOrders(double now, bool playerDown)
{
    std::vector<std::uint32_t> dropped;
    if (!playerDown)
        g_notTaken.clear();
    for (auto it = g_standing.begin(); it != g_standing.end();)
    {
        Standing &standing = *it;
        const auto helper = standing.helper.get();
        const double since = standing.lastLook < 0.0 ? 0.0 : now - standing.lastLook;
        standing.lastLook = now;
        if (helper && !standing.taken && helper->GetCurrentPackage() == standing.package)
            standing.taken = true;
        if (!helper || standing.taken)
        {
            ++it;
            continue;
        }
        // Knocked down or flying: no package runs, theirs or ours.
        const auto *state = helper->AsActorState();
        const bool knocked = (state && state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal) ||
                             helper->IsInRagdollState();
        if (!knocked)
            standing.untaken += since;
        if (standing.untaken < kNotTakenSeconds)
        {
            ++it;
            continue;
        }
        const std::string running = RunningOf(helper.get());
        End(standing, "never taken");
        log::warn("order: {} did not run it in {:.0f} s (running {}) -- no order for them until the player is up; "
                  "the combat area draws them over",
                  NameAndId(helper.get()), kNotTakenSeconds, running);
        g_notTaken.push_back(standing.helperId);
        dropped.push_back(standing.helperId);
        it = g_standing.erase(it);
    }
    return dropped;
}

void ForgetRunOrderRefusals()
{
    g_refused.clear();
    g_saidNoArray.clear();
    g_notTaken.clear();
    g_muted.clear();
}

std::size_t RunOrderCount()
{
    return g_standing.size();
}

std::uint32_t RunOrderHelperAt(std::size_t index)
{
    return index < g_standing.size() ? g_standing[index].helperId : 0;
}

} // namespace fhu::game
