#include "core/Partners.h"

#include <algorithm>

namespace fhu
{

namespace
{

// ASCII alone, as the game's string pool does it.
[[nodiscard]] char Lower(char c) noexcept
{
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

} // namespace

bool SameName(std::string_view a, std::string_view b) noexcept
{
    return std::ranges::equal(a, b, {}, Lower, Lower);
}

PartnerFalls::Heard PartnerFalls::Down(ActorId id, std::string_view mod, float seconds)
{
    const double left = seconds > 0.0f ? seconds : kPartnerWord; // no number is none
    PartnerFall *fall = Find(id);
    if (fall && SameName(fall->mod, mod))
    {
        fall->left = left;
        return Heard::Again;
    }
    std::erase(saidUp_, id);
    std::erase(over_, id);
    const PartnerFall begun{.id = id, .mod = std::string(mod), .left = left};
    if (fall)
    {
        *fall = begun;
        return Heard::TakenOver;
    }
    falls_.push_back(begun);
    return Heard::New;
}

bool PartnerFalls::Up(ActorId id, std::string_view mod)
{
    if (!End(id, mod))
        return false;
    saidUp_.push_back(id);
    return true;
}

bool PartnerFalls::Lost(ActorId id, std::string_view mod)
{
    return End(id, mod);
}

void PartnerFalls::Asked(ActorId id) noexcept
{
    if (PartnerFall *fall = Find(id))
    {
        fall->asked = true;
        fall->askedFor = 0.0;
    }
}

bool PartnerFalls::Tell(ActorId id, HelpState state) noexcept
{
    PartnerFall *fall = Find(id);
    if (!fall || fall->told == state)
        return false;
    fall->told = state;
    return true;
}

const PartnerFall *PartnerFalls::Of(ActorId id) const noexcept
{
    const auto found = std::ranges::find(falls_, id, &PartnerFall::id);
    return found == falls_.end() ? nullptr : &*found;
}

bool PartnerFalls::SaidUp(ActorId id) const noexcept
{
    return std::ranges::find(saidUp_, id) != saidUp_.end();
}

bool PartnerFalls::Over(ActorId id) const noexcept
{
    return std::ranges::find(over_, id) != over_.end();
}

void PartnerFalls::SeenUp(ActorId id) noexcept
{
    std::erase(over_, id);
}

std::vector<ActorId> PartnerFalls::Ids() const
{
    std::vector<ActorId> ids;
    for (const PartnerFall &fall : falls_)
        ids.push_back(fall.id);
    return ids;
}

std::vector<PartnerFall> PartnerFalls::Step(double seconds, const std::function<bool(ActorId)> &helped)
{
    std::vector<PartnerFall> silent;
    for (PartnerFall &fall : falls_)
    {
        if (fall.asked)
            fall.askedFor += seconds;
        else if (!helped(fall.id))
            fall.left -= seconds;
        if (fall.asked ? fall.askedFor >= kPartnerSilence : fall.left <= 0.0)
            silent.push_back(fall);
    }
    for (const PartnerFall &fall : silent)
    {
        Forget(fall.id);
        over_.push_back(fall.id);
    }
    return silent;
}

void PartnerFalls::Forget(ActorId id)
{
    std::erase_if(falls_, [id](const PartnerFall &fall) { return fall.id == id; });
}

void PartnerFalls::Clear() noexcept
{
    falls_.clear();
    saidUp_.clear();
    over_.clear();
}

PartnerFall *PartnerFalls::Find(ActorId id) noexcept
{
    const auto found = std::ranges::find(falls_, id, &PartnerFall::id);
    return found == falls_.end() ? nullptr : &*found;
}

bool PartnerFalls::End(ActorId id, std::string_view mod)
{
    const PartnerFall *fall = Find(id);
    if (!fall || !SameName(fall->mod, mod))
        return false;
    Forget(id);
    over_.push_back(id);
    return true;
}

} // namespace fhu

namespace fhu
{

void SlowMods::Note(std::string_view mod, bool slow)
{
    std::erase_if(slow_, [mod](const std::string &name) { return SameName(name, mod); });
    if (slow)
        slow_.emplace_back(mod);
}

bool SlowMods::Slow(std::string_view mod) const noexcept
{
    return std::ranges::any_of(slow_, [mod](const std::string &name) { return SameName(name, mod); });
}

} // namespace fhu
