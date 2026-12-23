#include "game/RunMode.h"

#include "game/Addresses.h"
#include "game/Log.h"
#include "game/Party.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace fhu::game
{
namespace
{

// What each helper's run was decided to be, the last time one began.
struct Chosen
{
    std::uint32_t helperId{0};
    RunMode mode{RunMode::RunnerStyle};
};
std::vector<Chosen> g_chosen;

RunMode ModeOf(std::uint32_t helperId)
{
    const auto found = std::ranges::find(g_chosen, helperId, &Chosen::helperId);
    if (found != g_chosen.end())
        return found->mode;
    return ReadHere() ? RunMode::RunnerStyle : RunMode::StopCombat;
}

bool FightWithMeLoaded()
{
    static const bool loaded = REX::W32::GetModuleHandleW(L"FightWithMe.dll") != nullptr;
    return loaded;
}

RE::CombatController *ControllerOf(const RE::Actor *actor)
{
    return actor ? const_cast<RE::Actor *>(actor)->GetActorRuntimeData().combatController : nullptr;
}

RE::AIProcess *ProcessOf(const RE::Actor *actor)
{
    return actor ? const_cast<RE::Actor *>(actor)->GetActorRuntimeData().currentProcess : nullptr;
}

// The behaviour tree's thread is the first thing in the behaviour controller
// (47364 on AE, 46099 on SE stops it there and leaves null).
bool TreeRuns(const RE::CombatController &controller)
{
    const auto *behaviour = reinterpret_cast<void *const *>(controller.behaviorController);
    return behaviour && *behaviour;
}

RE::TESCombatStyle *StyleInUse(RE::Actor *actor)
{
    using Get = RE::TESCombatStyle *(RE::Actor *);
    static REL::Relocation<Get *> get{addr::kGetCombatStyle};
    return get(actor);
}

// Sets the list's ExtraCombatStyle, or with null takes it off; under the
// list's own lock. Not the actor's setter: that one marks them changed for
// the save.
void PutExtraStyle(RE::Actor *actor, RE::TESCombatStyle *style)
{
    using Set = void(RE::ExtraDataList *, RE::TESCombatStyle *);
    static REL::Relocation<Set *> set{addr::kSetExtraCombatStyle};
    set(&actor->extraList, style);
}

// A style in memory of ours, no form: the engine reads it as it reads the
// record's. Kept for the session at one address, since the engine may hold
// the pointer a moment after it was taken off.
struct Runner
{
    std::uint32_t helperId{0};
    RE::ActorHandle helper;
    bool on{false};
    RE::TESCombatStyle *extraBefore{nullptr}; // somebody else's, put back
    std::unique_ptr<std::byte[]> memory{std::make_unique<std::byte[]>(sizeof(RE::TESCombatStyle))};

    [[nodiscard]] RE::TESCombatStyle *Style() const
    {
        return reinterpret_cast<RE::TESCombatStyle *>(memory.get());
    }
};
std::vector<Runner> g_runners;

// How much they use each kind of weapon stays: nothing is to be drawn or put
// away for a few seconds' run. So do the flanking and dual-wield flags.
void MakeRunner(RE::TESCombatStyle &style)
{
    auto &general = style.generalData;
    general.offensiveMult = 0.0f;
    general.defensiveMult = 0.0f;
    general.avoidThreatChance = 0.0f;
    auto &melee = style.meleeData;
    melee.attackIncapacitatedMult = 0.0f;
    melee.powerAttackIncapacitatedMult = 0.0f;
    melee.powerAttackBlockingMult = 0.0f;
    melee.bashMult = 0.0f;
    melee.bashRecoilMult = 0.0f;
    melee.bashAttackMult = 0.0f;
    melee.bashPowerAttackMult = 0.0f;
    melee.specialAttackMult = 0.0f;
    style.closeRangeData.circleMult = 0.0f;
    style.closeRangeData.fallbackMult = 0.0f;
    style.longRangeData.strafeMult = 0.0f;
}

void Release(Runner &runner)
{
    if (!runner.on)
        return;
    runner.on = false;
    const auto helper = runner.helper.get();
    if (!helper)
        return;
    // Only ours is taken off: another mod may have set its own on them during
    // the run, or taken the extra data off, and that stands.
    const auto *extra = helper->extraList.GetByType<RE::ExtraCombatStyle>();
    if (extra && extra->combatStyle == runner.Style())
        PutExtraStyle(helper.get(), runner.extraBefore);
    else
        log::debug("style: {} was given another style during the run -- left as it is", NameAndId(helper.get()));
    // What the engine itself would put there now: the package's, or the
    // record's, which may be Follower Tactics' tuned one.
    if (auto *controller = ControllerOf(helper.get()); controller && controller->combatStyle == runner.Style())
        controller->combatStyle = StyleInUse(helper.get());
    if (StyleInUse(helper.get()) == runner.Style())
        log::warn("style: {} does NOT fight by their own again: ours is still answered", NameAndId(helper.get()));
    else
        log::debug("style: {} fights by their own again", NameAndId(helper.get()));
}

// Who runs with nothing to hold them up: asked from the threads the actors'
// animations are told on, so ids alone, no lock.
std::array<std::atomic<std::uint32_t>, 8> g_clear{};

bool RunsClear(std::uint32_t id)
{
    return id != 0 && std::ranges::any_of(g_clear, [id](const auto &slot) {
               return slot.load(std::memory_order_relaxed) == id;
           });
}

// Dropped while they run. The engine's own for a stagger, a recoil, the
// shield and a bash; then TK Dodge RE's, which Ultimate NPC Dodging sends.
bool HoldsUp(const char *event)
{
    static constexpr std::array names{"staggerStart",   "recoilStart",    "recoilLargeStart", "blockStart",
                                      "bashStart",      "TKDodgeForward", "TKDodgeBack",      "TKDodgeLeft",
                                      "TKDodgeRight"};
    return event && std::ranges::any_of(names, [event](const char *name) { return _stricmp(name, event) == 0; });
}

struct AnimationEvent
{
    static bool Thunk(RE::IAnimationGraphManagerHolder *holder, const RE::BSFixedString &event)
    {
        const auto *actor = static_cast<const RE::TESObjectREFR *>(holder);
        if (actor && RunsClear(actor->GetFormID()) && HoldsUp(event.c_str()))
            return false;
        return original(holder, event);
    }
    static inline REL::Relocation<decltype(Thunk)> original;
};

struct Run
{
    std::uint32_t helperId{0};
    double startedAt{-1.0};
    float from{0.0f};
    float last{0.0f};
    bool wasAttacking{false}; // at the last look
};
std::vector<Run> g_runs;

Run &RunOf(std::uint32_t id)
{
    const auto found = std::ranges::find(g_runs, id, &Run::helperId);
    if (found != g_runs.end())
        return *found;
    g_runs.emplace_back().helperId = id;
    return g_runs.back();
}

bool Graph(RE::Actor *actor, const char *name)
{
    bool value = false;
    return actor->GetGraphVariableBool(name, value) && value;
}

} // namespace

bool ReadHere()
{
    static const bool here = [] {
        const auto version = REL::Module::get().version();
        return !REL::Module::IsVR() &&
               (version == REL::Version{1, 7, 104, 0} || version == REL::Version{1, 6, 1170, 0} ||
                version == REL::Version{1, 5, 97, 0});
    }();
    return here;
}

RunMode ChooseRunMode(RE::Actor *helper)
{
    if (!helper || !ReadHere())
        return RunMode::StopCombat;
    RunMode mode = RunMode::RunnerStyle;
    std::string why = "nobody else's style on them";
    // Ours from a run still on is no one else's.
    const bool ours = RunnerStyleOn(helper);
    const auto *controller = ControllerOf(helper);
    const auto *held = controller && !ours ? controller->combatStyle : nullptr;
    const auto *own = held ? StyleInUse(helper) : nullptr;
    if (FightWithMeLoaded())
    {
        mode = RunMode::IgnoreCombat;
        why = "Fight With Me is loaded";
    }
    else if (held && held != own)
    {
        mode = RunMode::IgnoreCombat;
        why = fmt::format("their combat holds the style {:08X}, the engine would give them {:08X}", held->GetFormID(),
                          own ? own->GetFormID() : 0u);
    }
    const std::uint32_t id = helper->GetFormID();
    auto chosen = std::ranges::find(g_chosen, id, &Chosen::helperId);
    const bool first = chosen == g_chosen.end();
    if (first)
        chosen = g_chosen.insert(g_chosen.end(), {id, mode});
    if (first || chosen->mode != mode)
        log::info("run: {} runs {} from now on: {}", NameAndId(helper), ToString(mode), why);
    chosen->mode = mode;
    return mode;
}

RunMode RunModeOf(const RE::Actor *helper)
{
    return ModeOf(helper ? helper->GetFormID() : 0);
}

std::string_view ToString(RunMode mode)
{
    switch (mode)
    {
    case RunMode::StopCombat:
        return "under the combat area, and out of combat by the order when stuck";
    case RunMode::IgnoreCombat:
        return "by the order, in combat";
    case RunMode::RunnerStyle:
        return "under the combat area, by the runner style";
    }
    return "?";
}

void KeepMuted(RE::Actor *helper)
{
    auto *controller = ControllerOf(helper);
    const auto *process = ProcessOf(helper);
    if (!controller || !process || !ReadHere() || !process->ignoringCombat)
        return;
    if (controller->ignoringCombat && !TreeRuns(*controller))
        return;
    using Call = void(RE::CombatController *);
    static REL::Relocation<Call *> mute{addr::kMuteCombatAI};
    mute(controller);
}

bool UnmuteIfLeft(RE::Actor *helper)
{
    auto *controller = ControllerOf(helper);
    const auto *process = ProcessOf(helper);
    if (!controller || !process || !ReadHere() || process->ignoringCombat || !controller->ignoringCombat)
        return false;
    using Call = void(RE::CombatController *);
    static REL::Relocation<Call *> unmute{addr::kUnmuteCombatAI};
    unmute(controller);
    return true;
}

bool KeepRunnerStyle(RE::Actor *helper)
{
    auto *controller = ControllerOf(helper);
    if (!controller || !ReadHere())
        return false;
    auto runner = std::ranges::find(g_runners, helper->GetFormID(), &Runner::helperId);
    if (runner == g_runners.end())
    {
        g_runners.emplace_back().helperId = helper->GetFormID();
        runner = std::prev(g_runners.end());
    }
    if (!runner->on)
    {
        const auto *own = StyleInUse(helper);
        if (!own || own == runner->Style())
            return false;
        std::memcpy(runner->memory.get(), static_cast<const void *>(own), sizeof(RE::TESCombatStyle));
        MakeRunner(*runner->Style());
        runner->helper = helper->GetHandle();
        const auto *extra = helper->extraList.GetByType<RE::ExtraCombatStyle>();
        runner->extraBefore = extra ? extra->combatStyle : nullptr;
        PutExtraStyle(helper, runner->Style());
        runner->on = true;
        log::debug("style: {} runs by the runner style now (own {:08X}: offensive {:.2f}, defensive {:.2f}, avoid "
                  "{:.2f}, circle {:.2f}, fallback {:.2f}); the engine answers {}",
                  NameAndId(helper), own->GetFormID(), own->generalData.offensiveMult, own->generalData.defensiveMult,
                  own->generalData.avoidThreatChance, own->closeRangeData.circleMult, own->closeRangeData.fallbackMult,
                  StyleInUse(helper) == runner->Style() ? "ours" : "ANOTHER");
    }
    // The controller's own pointer, which a few of the numbers are read
    // through; without the engine's setter, which has what they carry sorted
    // anew.
    controller->combatStyle = runner->Style();
    return true;
}

void ReleaseRunnerStyle(RE::Actor *helper)
{
    if (!helper)
        return;
    const auto runner = std::ranges::find(g_runners, helper->GetFormID(), &Runner::helperId);
    if (runner != g_runners.end())
        Release(*runner);
}

void ReleaseAllRunnerStyles()
{
    for (Runner &runner : g_runners)
        Release(runner);
}

bool RunnerStyleOn(const RE::Actor *helper)
{
    return helper && std::ranges::any_of(g_runners, [id = helper->GetFormID()](const Runner &r) {
               return r.helperId == id && r.on;
           });
}

void ForgetRunnerStyles()
{
    // The memory stays: an actor on their way out may still point at it.
    for (Runner &runner : g_runners)
        runner.on = false;
    g_chosen.clear();
}

void InstallRunFilter()
{
    if (!ReadHere())
        return;
    // Character's IAnimationGraphManagerHolder (at 0x38), NotifyAnimationGraph.
    REL::Relocation<std::uintptr_t> table{RE::VTABLE_Character[3]};
    AnimationEvent::original = table.write_vfunc(0x1, AnimationEvent::Thunk);
    log::info("run: a runner's stagger, shield, bash and dodge can be dropped");
}

void KeepRunClear(RE::Actor *helper)
{
    if (!helper || !ReadHere())
        return;
    const std::uint32_t id = helper->GetFormID();
    const bool first = !RunsClear(id);
    if (first)
    {
        const auto slot = std::ranges::find_if(g_clear, [](const auto &s) { return s.load() == 0; });
        if (slot == g_clear.end())
            return;
        slot->store(id);
    }
    auto *state = helper->AsActorState();
    if (!state)
        return;
    const auto at = static_cast<int>(state->GetAttackState());
    const bool attacking = helper->IsAttacking();
    Run &run = RunOf(id);
    // An attack under way as the run begins, or held over a whole look.
    const bool stuck = attacking && (first || run.wasAttacking);
    run.wasAttacking = attacking;
    const bool blocking = Graph(helper, "IsBlocking");
    if (stuck)
    {
        // As the engine ends one itself (38543): the graph told, the state
        // cleared.
        const bool said = helper->NotifyAnimationGraph("attackStop");
        state->actorState1.meleeAttackState = RE::ATTACK_STATE_ENUM::kNone;
        log::debug("clear: {} in an attack ({}, state {}) -- ended, the animation said {}; attacking now {}",
                  NameAndId(helper), first ? "as the run began" : "held over a look", at, said, helper->IsAttacking());
    }
    if (blocking)
    {
        const bool said = helper->NotifyAnimationGraph("blockStop");
        state->actorState2.wantBlocking = 0;
        log::debug("clear: {} had the shield up -- lowered, the animation said {}", NameAndId(helper), said);
    }
}

void EndRunClear(std::uint32_t helperId)
{
    for (auto &slot : g_clear)
        if (helperId != 0 && slot.load() == helperId)
            slot.store(0);
}

void EndAllRunClear()
{
    for (auto &slot : g_clear)
        slot.store(0);
}

void NoteRun(RE::Actor *helper, float distance, double now)
{
    if (!helper)
        return;
    Run &run = RunOf(helper->GetFormID());
    if (run.startedAt < 0.0)
    {
        run.startedAt = now;
        run.from = distance;
    }
    run.last = distance;
}

void EndRun(RE::Actor *helper, std::uint32_t helperId, const char *how, double now)
{
    const auto run = std::ranges::find(g_runs, helperId, &Run::helperId);
    if (run == g_runs.end())
        return;
    if (run->startedAt >= 0.0)
        log::info("run: {}: {} -- {:.0f} -> {:.0f} in {:.1f} s",
                  helper ? NameAndId(helper) : fmt::format("{:08X}", helperId), how, run->from, run->last,
                  now - run->startedAt);
    g_runs.erase(run);
}

void ForgetRuns()
{
    g_runs.clear();
}

} // namespace fhu::game
