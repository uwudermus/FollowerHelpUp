#include "core/Outcomes.h"

#include <algorithm>

namespace fhu
{

const char *Word(RoseHow how) noexcept
{
    switch (how)
    {
    case RoseHow::Helper:
        return "helper";
    case RoseHow::Healed:
        return "healed";
    case RoseHow::Won:
        return "won";
    case RoseHow::Self:
    default:
        return "self";
    }
}

std::vector<FallNews> FallOutcomes::Step(std::span<const FallLook> looks, double now)
{
    std::vector<FallNews> news;
    std::erase_if(falls_, [&](const Fall &fall) {
        const auto look = std::ranges::find(looks, fall.id, &FallLook::id);
        if (look == looks.end())
            return !fall.taken; // gone: nothing to say; a taken one stays taken until seen
        if (look->dead)
            return true;
        if (look->down)
            return !fall.taken && !look->ours; // still lying; another's now ends ours quietly
        if (!fall.taken)
            news.push_back({FallNews::Kind::Rose, fall.id, fall.how, (std::max)(0.0, now - fall.since)});
        return true;
    });
    for (const FallLook &look : looks)
        if (look.down && look.ours && !look.dead && std::ranges::find(falls_, look.id, &Fall::id) == falls_.end())
        {
            falls_.push_back({look.id, now});
            news.push_back({FallNews::Kind::Fell, look.id});
        }
    return news;
}

void FallOutcomes::Note(ActorId id, RoseHow how) noexcept
{
    const auto fall = std::ranges::find(falls_, id, &Fall::id);
    if (fall != falls_.end())
        fall->how = how;
}

bool FallOutcomes::Take(ActorId id, bool oursNow, double now)
{
    const auto fall = std::ranges::find(falls_, id, &Fall::id);
    if (fall == falls_.end())
    {
        if (!oursNow)
            return false;
        falls_.push_back({id, now, RoseHow::Self, true});
        return true;
    }
    if (fall->taken)
        return false;
    fall->taken = true;
    return true;
}

bool FallOutcomes::Pending() const noexcept
{
    return std::ranges::any_of(falls_, [](const Fall &f) { return !f.taken; });
}

bool FallOutcomes::Taken(ActorId id) const noexcept
{
    return std::ranges::any_of(falls_, [id](const Fall &f) { return f.id == id && f.taken; });
}

bool FallOutcomes::FellAgain(ActorId id) noexcept
{
    return std::erase_if(falls_, [id](const Fall &f) { return f.id == id && f.taken; }) > 0;
}

bool FallOutcomes::Ours(ActorId id) const noexcept
{
    return std::ranges::any_of(falls_, [id](const Fall &f) { return f.id == id && !f.taken; });
}

void FallOutcomes::End(ActorId id) noexcept
{
    std::erase_if(falls_, [id](const Fall &f) { return f.id == id; });
}

void FallOutcomes::Forget() noexcept
{
    falls_.clear();
}

} // namespace fhu
