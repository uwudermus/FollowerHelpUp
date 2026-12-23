#pragma once
// The end of a pair. Animation Injector puts a pair's exit into its clips, an
// event a little before their end, and the graph leaves the pair on it. On
// Skyrim 1.5.97 and 1.7.104 that event never comes (1.2.0, seen in play): the
// clips play out and both stand frozen in the last pose until Animation
// Injector's own limit of 15 s breaks the pair off. The same event sent to the
// two of them ends it as it should, so it is sent by us.
// No Skyrim.

#include <string>
#include <string_view>

namespace fhu
{

// How long after the exit's time a pair still on is taken for a stuck one.
inline constexpr float kPairOverdue = 0.8f;

// The event that ends the pair begun by `start`, by the names in
// FollowerHelpUp.xml (FHUP_HelpUpX starts FHUP_PairX) and Animation Injector's
// own way of naming; empty when `start` is not one of ours.
inline std::string PairExitEvent(std::string_view start)
{
    constexpr std::string_view ours = "FHUP_HelpUp";
    if (!start.starts_with(ours))
        return {};
    return "AI_FollowerHelpUp_FHUP_Pair" + std::string{start.substr(ours.size())} + "_Exit";
}

// Whether Animation Injector ends its pairs itself on this game: on 1.6 it does
// (1.6.1170, 81 of 81), on 1.5.97 and 1.7.104 it never did. Where it does, ours
// is only for a stuck one, and comes late.
[[nodiscard]] constexpr bool InjectorEndsPairs(int major, int minor) noexcept
{
    return major == 1 && minor == 6;
}

// On Skyrim 1.7 every pair is let go at least this long before its clip ends
// (the user, 2026-12-22): both stood still at the end of one there.
inline constexpr float kSoonerOn17 = 0.2f;

// When a pair is let go: `length` of its clip less `before`, the XML's Exit.
[[nodiscard]] constexpr float PairExitAt(float length, float before, int major, int minor) noexcept
{
    const bool sooner = major == 1 && minor == 7 && before < kSoonerOn17;
    return length - (sooner ? kSoonerOn17 : before);
}

// `played` and `exitAt`: seconds since the pair began.
[[nodiscard]] constexpr bool LetPairGo(float played, float exitAt, bool injectorEndsIt) noexcept
{
    return played >= (injectorEndsIt ? exitAt + kPairOverdue : exitAt);
}

} // namespace fhu
