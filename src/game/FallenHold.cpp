#include "game/FallenHold.h"

#include "game/Acheron.h"
#include "game/Log.h"
#include "game/OwnFall.h"
#include "game/Partners.h"
#include "game/Party.h"
#include "game/PlayerDown.h"
#include "game/PlayerPulse.h"
#include "game/State.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

namespace fhu::game
{
namespace
{

struct Asked
{
    std::uint32_t id{0};
    RE::ActorHandle actor;
    RaiseAnswer answer;
    std::string by;  // who was asked, for the log
    std::string mod; // a partner's name
    bool judged{false};        // how fast it answered
    bool told{false};          // that they are up
    bool animationTold{false}; // whether it played
};
std::vector<Asked> g_asked;
SlowMods g_slow;
constexpr float kWatchedFor = 10.0f;

double SteadySeconds()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
// Real time between two frames, a pause among them not counted as more than a
// hitch: Papyrus, which the answer comes through, does not know the game's
// slow motion.
double g_watchedAt = 0.0;
constexpr double kLongestFrame = 0.25;

void NoteSlow(const std::string &mod, bool slow)
{
    if (g_slow.Slow(mod) == slow)
        return;
    g_slow.Note(mod, slow);
    if (slow)
        log::info("raise: \"{}\" answered too late for the animation -- from now on it is raised without one, and the "
                  "helper is not put by them, until it answers in time again",
                  mod);
    else
        log::info("raise: \"{}\" answered in time again -- the animation is back", mod);
}

void Forget(std::uint32_t id)
{
    std::erase_if(g_asked, [id](const Asked &a) { return a.id == id; });
}

} // namespace

Hold HoldOf(RE::Actor *actor)
{
    if (!actor)
        return Hold::None;
    HoldSeen seen;
    seen.player = actor->IsPlayerRef();
    seen.partner = PartnerHolds(actor);
    // With a partner's file there the own fall never begins.
    if (seen.partner && seen.player && PlayerDownByOwnFall())
    {
        RefusePartner(actor->GetFormID());
        seen.partner = false;
    }
    seen.partnerThere = AnyPartnerMod();
    seen.deathAlternative = seen.player && PlayerDown();
    seen.acheron = AcheronDefeated(actor);
    seen.shadowRuns = seen.player && ShadowOfSkyrimRunning();
    seen.shadowHolds = seen.shadowRuns && ShadowOfSkyrimHolds();
    const auto *state = actor->AsActorState();
    seen.bleedingOut = state && state->IsBleedingOut();
    seen.partnerOver = PartnerOver(actor->GetFormID(), seen.bleedingOut);
    return WhoHolds(seen);
}

bool AskToRaise(Hold hold, RE::Actor *actor, float healthShare)
{
    if (!actor || !AnswersRaise(hold))
        return false;
    std::string by = ToString(hold);
    std::string mod;
    if (hold == Hold::Partner)
    {
        mod = PartnerOf(actor->GetFormID());
        by = fmt::format("\"{}\"", mod);
        if (!AskPartner(actor, healthShare))
            return false;
    }
    else if (hold == Hold::DeathAlternative)
    {
        if (!RaisePlayer(healthShare))
            return false;
    }
    else
        AcheronRescue(actor);
    const double now = SteadySeconds();
    Forget(actor->GetFormID());
    if (g_asked.empty())
        g_watchedAt = now;
    g_asked.push_back({actor->GetFormID(), actor->GetHandle(), {.hold = hold}, by, mod});
    // Whether the player is updated while the mod holds them (Death
    // Alternative switches their AI off): the animation is stepped from it.
    log::info("raise: {} asked to stand {} up; the player's last frame {:.2f} s ago", by, NameAndId(actor),
              now - LastPlayerPulse());
    return true;
}

const RaiseAnswer *AnswerFor(std::uint32_t id)
{
    const auto found = std::ranges::find(g_asked, id, &Asked::id);
    return found == g_asked.end() ? nullptr : &found->answer;
}

void NoteAnimation(std::uint32_t id, bool played, const char *why)
{
    const auto found = std::ranges::find(g_asked, id, &Asked::id);
    if (found == g_asked.end() || found->animationTold)
        return;
    found->animationTold = true;
    const auto actor = found->actor.get();
    log::info("raise: {}, down by {} -- {}{}", actor ? NameAndId(actor.get()) : fmt::format("{:08X}", id),
              found->by, played ? "the animation PLAYED" : "NO animation: ", played ? "" : why);
}

void WatchRaiseAnswers()
{
    if (g_asked.empty())
        return;
    const auto lock = LockState();
    const double now = SteadySeconds();
    const auto seconds = static_cast<float>(std::clamp(now - g_watchedAt, 0.0, kLongestFrame));
    g_watchedAt = now;
    for (Asked &asked : g_asked)
    {
        const auto actor = asked.actor.get();
        if (!actor)
        {
            asked.answer.clock = kWatchedFor;
            continue;
        }
        AnswerSeen seen;
        seen.holds = HoldOf(actor.get()) == asked.answer.hold;
        seen.saidUp = asked.answer.hold == Hold::Partner ? PartnerSaidUp(asked.id) : DeathAlternativeSaidUp();
        seen.awake = actor->IsAIEnabled();
        StepAnswer(asked.answer, seen, seconds);
        const RaiseAnswer &answer = asked.answer;
        if (const Pace pace = PaceOf(answer); !asked.mod.empty() && !asked.judged && pace != Pace::NotYet)
        {
            asked.judged = true;
            NoteSlow(asked.mod, pace == Pace::TooLate);
        }
        if (!asked.told && answer.upAt >= 0.0f)
        {
            asked.told = true;
            log::info("raise: {} had {} up {:.2f} s after it was asked (let go of them after {:.2f} s), {} frames",
                      asked.by, NameAndId(actor.get()), answer.upAt, answer.letGoAt, answer.frames);
        }
        else if (!asked.told && answer.clock >= kWatchedFor)
            log::info("raise: {} did not say that {} is up in {:.0f} s ({})", asked.by,
                      NameAndId(actor.get()), kWatchedFor,
                      answer.letGoAt < 0.0f ? fmt::format("has them down still")
                                            : fmt::format("let go of them after {:.2f} s", answer.letGoAt));
    }
    for (const Asked &asked : g_asked)
        if (asked.answer.clock >= kWatchedFor)
            NoteAnimation(asked.id, false, "nothing was heard of it");
    std::erase_if(g_asked, [](const Asked &a) { return a.answer.clock >= kWatchedFor; });
}

bool PartnerSlow(RE::Actor *fallen)
{
    return fallen && HoldOf(fallen) == Hold::Partner && g_slow.Slow(PartnerOf(fallen->GetFormID()));
}

void StoodBeforeAnswer(std::uint32_t id)
{
    const auto found = std::ranges::find(g_asked, id, &Asked::id);
    if (found != g_asked.end() && !found->mod.empty())
    {
        found->judged = true;
        NoteSlow(found->mod, true);
    }
}

void ForgetRaiseAnswers()
{
    g_asked.clear();
}

} // namespace fhu::game
