#include "game/Partners.h"

#include "game/HelpUp.h"
#include "game/Log.h"
#include "game/Outcomes.h"
#include "game/OwnFall.h"
#include "game/Party.h"
#include "game/Tick.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <mutex>
#include <string_view>
#include <system_error>
#include <utility>

namespace fhu::game
{
namespace
{

// The names of the API: never to change once released.
constexpr const char *kDown = "FHU_Down";
constexpr const char *kUp = "FHU_Up";
constexpr const char *kLost = "FHU_Lost";
constexpr const char *kHelp = "FHU_Help";
constexpr const char *kRaise = "FHU_Raise";
// Case B: our fall, their consequence (game/Outcomes.h).
constexpr const char *kFell = "FHU_Fell";
constexpr const char *kRose = "FHU_Rose";
constexpr const char *kDefeat = "FHU_Defeat";
constexpr const char *kTake = "FHU_Take";

// From the game's folder, as the animation's files are looked for.
constexpr const char *kFolder = "Data/SKSE/Plugins/FollowerHelpUp/Partners";
// A mod that takes the player's lost fall (FHU_Take after FHU_Defeat): not a
// partner, whose file turns the own fall off.
constexpr const char *kTakerFolder = "Data/SKSE/Plugins/FollowerHelpUp/Takers";

std::vector<std::string> g_mods;   // settled in InstallPartners
std::vector<std::string> g_takers; // the same

struct Word
{
    const char *event;
    std::uint32_t id;
    std::string mod;
    float number;
};

std::mutex g_lock; // over what is below
PartnerFalls g_falls;
std::vector<Word> g_words; // to go out
double g_steppedAt{-1.0};

std::atomic<bool> g_noActorSaid{false};
std::vector<std::string> g_noFileSaid; // g_lock too

class PartnerEvents final : public RE::BSTEventSink<SKSE::ModCallbackEvent>
{
  public:
    RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent *event,
                                          RE::BSTEventSource<SKSE::ModCallbackEvent> *) override
    {
        const char *raw = event ? event->eventName.c_str() : nullptr;
        const std::string_view name = raw ? raw : "";
        const bool down = SameName(name, kDown);
        const bool up = SameName(name, kUp);
        const bool take = SameName(name, kTake);
        if (!down && !up && !take && !SameName(name, kLost))
            return RE::BSEventNotifyControl::kContinue;

        const char *said = event->strArg.c_str();
        const std::string_view mod = said ? said : "";
        auto *actor = event->sender ? event->sender->As<RE::Actor>() : nullptr;
        if (!actor)
        {
            if (!g_noActorSaid.exchange(true))
                log::warn("partner: {} from \"{}\" with no actor as its sender -- it must be sent from the fallen "
                          "actor (akActor.SendModEvent); not taken",
                          name, mod);
            return RE::BSEventNotifyControl::kContinue;
        }
        const std::uint32_t id = actor->GetFormID();
        if (take)
            HearTake(actor, id, mod);
        else if (down)
            HearDown(id, mod, event->numArg);
        else
            HearEnd(id, mod, up);
        return RE::BSEventNotifyControl::kContinue;
    }

  private:
    // Only noted here: the player's by the own fall's wait, a follower's at the
    // next look.
    static void HearTake(RE::Actor *actor, std::uint32_t id, std::string_view mod)
    {
        if (!actor->IsPlayerRef())
        {
            HearFollowerTake(id, mod);
            // After the take is noted: the look clears in that order. Not from
            // under a mod that has them down by its own word.
            if (!PartnerHolds(actor))
                LetKeptGo(id, true);
            return;
        }
        if (HearDefeatTaken(mod))
            log::info("consequence: \"{}\" takes the player's lost fall", mod);
        else
            log::info("consequence: \"{}\" would take the player's fall, but it is not waiting for a taker "
                      "(not lost, already taken, or the wait is over) -- not taken",
                      mod);
    }

    static void HearDown(std::uint32_t id, std::string_view mod, float seconds)
    {
        // No name, no mod to judge or to name: not taken.
        if (mod.empty())
        {
            log::debug("partner: a fall said with no mod's name -- not taken");
            return;
        }
        PartnerFalls::Heard heard;
        bool noFile = false;
        const auto same = [mod](const std::string &name) { return SameName(name, mod); };
        {
            const std::scoped_lock lock(g_lock);
            heard = g_falls.Down(id, mod, seconds);
            noFile = std::ranges::none_of(g_mods, same) && std::ranges::none_of(g_noFileSaid, same);
            if (noFile)
                g_noFileSaid.emplace_back(mod);
        }
        if (heard == PartnerFalls::Heard::Again)
            return;
        // The id alone: this is the script's thread, not the game's, and an
        // actor's name is read on the game's.
        log::info("partner: {:08X} is down, says \"{}\" ({:.1f} s){}", id, mod, seconds,
                  heard == PartnerFalls::Heard::TakenOver ? " -- taken over from another mod" : "");
        if (noFile)
            log::warn("partner: \"{}\" has no file of its name in {} -- helped all the same, but Fall instead of "
                      "dying does not make way for it, and the menu does not name it",
                      mod, kFolder);
        RouseTick();
    }

    static void HearEnd(std::uint32_t id, std::string_view mod, bool up)
    {
        std::string holder;
        bool taken = false;
        {
            const std::scoped_lock lock(g_lock);
            if (const PartnerFall *fall = g_falls.Of(id))
                holder = fall->mod;
            taken = up ? g_falls.Up(id, mod) : g_falls.Lost(id, mod);
        }
        if (taken)
        {
            log::info("partner: {:08X} {}, says \"{}\"", id, up ? "is up" : "is lost to us", mod);
            LetKeptGo(id, false);
        }
        else
            log::debug("partner: \"{}\" says that {:08X} {}, but {} -- not taken", mod, id,
                      up ? "is up" : "is lost",
                      holder.empty() ? std::string{"is not down by anyone's word"}
                                     : fmt::format("\"{}\" has them", holder));
    }
};
PartnerEvents g_events;

} // namespace

namespace
{
// The names of the files in one folder, without their .txt.
std::vector<std::string> NamesIn(const char *folder)
{
    std::vector<std::string> names;
    std::error_code error;
    for (std::filesystem::directory_iterator at{folder, error}, end; !error && at != end; at.increment(error))
        if (_wcsicmp(at->path().extension().c_str(), L".txt") == 0)
        {
            const std::u8string stem = at->path().stem().u8string();
            names.emplace_back(stem.begin(), stem.end());
        }
    std::ranges::sort(names);
    return names;
}
} // namespace

void InstallPartners()
{
    g_mods = NamesIn(kFolder);
    g_takers = NamesIn(kTakerFolder);
    auto *source = SKSE::GetModCallbackEventSource();
    if (source)
        source->AddEventSink(&g_events);
    std::string names;
    for (const std::string &mod : g_mods)
        names += fmt::format("{}\"{}\"", names.empty() ? "" : ", ", mod);
    log::info("partner: {} other mods' falls; by their files: {}",
              source ? "listening for" : "NO mod events from SKSE, deaf to", names.empty() ? "none" : names);
    std::string takers;
    for (const std::string &mod : g_takers)
        takers += fmt::format("{}\"{}\"", takers.empty() ? "" : ", ", mod);
    log::info("consequence: mods that take the player's lost fall, by their files: {}",
              takers.empty() ? "none" : takers);
}

const std::vector<std::string> &TakerMods() noexcept
{
    return g_takers;
}

void SayFell(std::uint32_t id)
{
    const std::scoped_lock lock(g_lock);
    g_words.push_back({kFell, id, "", 0.0f});
}

void SayRose(std::uint32_t id, std::string_view how, float seconds)
{
    const std::scoped_lock lock(g_lock);
    g_words.push_back({kRose, id, std::string(how), seconds});
}

void SayDefeat(std::uint32_t id, float seconds)
{
    const std::scoped_lock lock(g_lock);
    g_words.push_back({kDefeat, id, "", seconds});
}

const std::vector<std::string> &PartnerMods() noexcept
{
    return g_mods;
}

bool AnyPartnerMod() noexcept
{
    return !g_mods.empty();
}

bool PartnerHolds(RE::Actor *actor)
{
    if (!actor)
        return false;
    const std::scoped_lock lock(g_lock);
    return g_falls.Of(actor->GetFormID()) != nullptr;
}

bool AnyPartnerFall()
{
    const std::scoped_lock lock(g_lock);
    return !g_falls.Empty();
}

bool PartnerAsked(std::uint32_t id)
{
    const std::scoped_lock lock(g_lock);
    const PartnerFall *fall = g_falls.Of(id);
    return fall && fall->asked;
}

bool PartnerSaidUp(std::uint32_t id)
{
    const std::scoped_lock lock(g_lock);
    return g_falls.SaidUp(id);
}

bool PartnerOver(std::uint32_t id, bool bleedingOut)
{
    const std::scoped_lock lock(g_lock);
    if (!bleedingOut)
        g_falls.SeenUp(id);
    return g_falls.Over(id);
}

void RefusePartner(std::uint32_t id)
{
    {
        const std::scoped_lock lock(g_lock);
        g_falls.Forget(id);
    }
    log::info("partner: not taken -- the player is down by Fall instead of dying, and it ends by its own rules");
}

std::string PartnerOf(std::uint32_t id)
{
    const std::scoped_lock lock(g_lock);
    const PartnerFall *fall = g_falls.Of(id);
    return fall ? fall->mod : std::string{};
}

bool AskPartner(RE::Actor *actor, float healthShare)
{
    if (!actor)
        return false;
    const std::uint32_t id = actor->GetFormID();
    const std::scoped_lock lock(g_lock);
    const PartnerFall *fall = g_falls.Of(id);
    if (!fall)
        return false;
    // Noted before it goes out: the answer may come inside the sending.
    g_words.push_back({kRaise, id, fall->mod, healthShare});
    g_falls.Asked(id);
    return true;
}

std::vector<std::uint32_t> StepPartners(double now, const std::function<bool(std::uint32_t)> &helped)
{
    std::vector<std::uint32_t> ids;
    {
        const std::scoped_lock lock(g_lock);
        if (g_falls.Empty())
        {
            g_steppedAt = -1.0;
            return {};
        }
        ids = g_falls.Ids();
    }
    std::erase_if(ids, [](std::uint32_t id) {
        auto *actor = RE::TESForm::LookupByID<RE::Actor>(id);
        return actor && !actor->IsDead();
    });
    std::vector<PartnerFall> silent;
    {
        const std::scoped_lock lock(g_lock);
        for (const std::uint32_t id : ids)
            g_falls.Forget(id);
        const double seconds = g_steppedAt < 0.0 ? 0.0 : (std::max)(0.0, now - g_steppedAt);
        g_steppedAt = now;
        silent = g_falls.Step(seconds, helped);
    }
    for (const std::uint32_t id : ids)
        log::info("partner: {:08X} is dead or gone -- no longer down by anyone's word", id);
    std::vector<std::uint32_t> unanswered;
    for (const PartnerFall &fall : silent)
    {
        log::warn("partner: \"{}\" {} -- {:08X} is taken as up until it says \"down\" again", fall.mod,
                  fall.asked ? "was asked to raise and said nothing in 10 s" : "said nothing more within its time",
                  fall.id);
        if (fall.asked)
            unanswered.push_back(fall.id);
    }
    return unanswered;
}

void TellPartners(const std::function<HelpState(std::uint32_t)> &stateOf)
{
    std::vector<std::uint32_t> ids;
    {
        const std::scoped_lock lock(g_lock);
        ids = g_falls.Ids();
    }
    for (const std::uint32_t id : ids)
    {
        const HelpState state = stateOf(id);
        std::string mod;
        {
            const std::scoped_lock lock(g_lock);
            if (!g_falls.Tell(id, state))
                continue;
            mod = g_falls.Of(id)->mod;
            g_words.push_back({kHelp, id, mod, static_cast<float>(state)});
        }
        log::info("partner: \"{}\" told of {:08X}: {}", mod, id,
                  state == HelpState::By         ? "a helper is by them"
                  : state == HelpState::OnTheWay ? "a helper is on the way"
                                                 : "nobody is helping");
    }
}

void FlushPartnerEvents()
{
    std::vector<Word> words;
    {
        const std::scoped_lock lock(g_lock);
        if (g_words.empty())
            return;
        words.swap(g_words);
    }
    auto *source = SKSE::GetModCallbackEventSource();
    if (!source)
        return;
    for (const Word &word : words)
        if (auto *actor = RE::TESForm::LookupByID<RE::Actor>(word.id))
        {
            SKSE::ModCallbackEvent event{word.event, word.mod, word.number, actor};
            source->SendEvent(&event);
        }
}

void ForgetPartners()
{
    const std::scoped_lock lock(g_lock);
    g_falls.Clear();
    g_words.clear();
    g_steppedAt = -1.0;
}

} // namespace fhu::game
