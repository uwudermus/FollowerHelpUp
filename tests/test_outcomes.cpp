// What we tell of our falls over the API, case B (core/Outcomes.h).
#include "core/Outcomes.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <string_view>
#include <vector>

using namespace fhu;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr ActorId kPlayer = 0x14;
constexpr ActorId kLydia = 0xA2C94;

FallLook Up(ActorId id)
{
    return {id, false, false, false};
}
FallLook DownOurs(ActorId id)
{
    return {id, true, true, false};
}
FallLook DownTheirs(ActorId id)
{
    return {id, true, false, false};
}
FallLook Dead(ActorId id)
{
    return {id, true, false, true};
}

std::vector<FallNews> Look(FallOutcomes &outcomes, std::vector<FallLook> looks, double now)
{
    return outcomes.Step(looks, now);
}
} // namespace

TEST_CASE("the words of how they stood", "[outcomes]")
{
    REQUIRE(std::string_view(Word(RoseHow::Self)) == "self");
    REQUIRE(std::string_view(Word(RoseHow::Helper)) == "helper");
    REQUIRE(std::string_view(Word(RoseHow::Healed)) == "healed");
    REQUIRE(std::string_view(Word(RoseHow::Won)) == "won");
}

TEST_CASE("a fall of ours: fell once, rose once, with the seconds", "[outcomes]")
{
    FallOutcomes outcomes;
    REQUIRE(Look(outcomes, {Up(kPlayer), Up(kLydia)}, 1.0).empty());
    auto news = Look(outcomes, {Up(kPlayer), DownOurs(kLydia)}, 2.0);
    REQUIRE(news.size() == 1);
    REQUIRE(news[0].kind == FallNews::Kind::Fell);
    REQUIRE(news[0].id == kLydia);
    REQUIRE(Look(outcomes, {Up(kPlayer), DownOurs(kLydia)}, 3.0).empty());
    REQUIRE(outcomes.Ours(kLydia));
    news = Look(outcomes, {Up(kPlayer), Up(kLydia)}, 9.5);
    REQUIRE(news.size() == 1);
    REQUIRE(news[0].kind == FallNews::Kind::Rose);
    REQUIRE(news[0].how == RoseHow::Self);
    REQUIRE_THAT(news[0].seconds, WithinAbs(7.5, 1e-9));
    REQUIRE(Look(outcomes, {Up(kPlayer), Up(kLydia)}, 10.0).empty());
    REQUIRE(outcomes.Empty());
}

TEST_CASE("how they stood is what we noted last", "[outcomes]")
{
    FallOutcomes outcomes;
    Look(outcomes, {DownOurs(kPlayer)}, 0.0);
    outcomes.Note(kPlayer, RoseHow::Healed);
    outcomes.Note(kPlayer, RoseHow::Helper);
    const auto news = Look(outcomes, {Up(kPlayer)}, 4.0);
    REQUIRE(news.size() == 1);
    REQUIRE(news[0].how == RoseHow::Helper);
}

TEST_CASE("a note for one not down by us is nothing", "[outcomes]")
{
    FallOutcomes outcomes;
    outcomes.Note(kLydia, RoseHow::Helper);
    Look(outcomes, {DownOurs(kLydia)}, 0.0);
    const auto news = Look(outcomes, {Up(kLydia)}, 1.0);
    REQUIRE(news.size() == 1);
    REQUIRE(news[0].how == RoseHow::Self);
}

TEST_CASE("a note does not outlive its fall", "[outcomes]")
{
    FallOutcomes outcomes;
    Look(outcomes, {DownOurs(kLydia)}, 0.0);
    outcomes.Note(kLydia, RoseHow::Helper);
    Look(outcomes, {Up(kLydia)}, 1.0);
    Look(outcomes, {DownOurs(kLydia)}, 2.0);
    const auto news = Look(outcomes, {Up(kLydia)}, 3.0);
    REQUIRE(news.size() == 1);
    REQUIRE(news[0].how == RoseHow::Self);
}

TEST_CASE("death, leaving or another's hold end a fall with nothing said", "[outcomes]")
{
    FallOutcomes outcomes;
    Look(outcomes, {DownOurs(kLydia)}, 0.0);
    REQUIRE(Look(outcomes, {Dead(kLydia)}, 1.0).empty());
    REQUIRE(outcomes.Empty());

    Look(outcomes, {DownOurs(kLydia)}, 2.0);
    REQUIRE(Look(outcomes, {}, 3.0).empty()); // left the party, or the loaded area
    REQUIRE(outcomes.Empty());

    Look(outcomes, {DownOurs(kPlayer)}, 4.0);
    // A mod of case A said "down", or the player's fall was handed over.
    REQUIRE(Look(outcomes, {DownTheirs(kPlayer)}, 5.0).empty());
    REQUIRE(outcomes.Empty());
    REQUIRE(Look(outcomes, {Up(kPlayer)}, 6.0).empty());
}

TEST_CASE("one not ours who falls is not told of", "[outcomes]")
{
    FallOutcomes outcomes;
    REQUIRE(Look(outcomes, {DownTheirs(kLydia)}, 0.0).empty());
    REQUIRE(Look(outcomes, {Up(kLydia)}, 1.0).empty());
    REQUIRE(Look(outcomes, {Dead(kLydia)}, 2.0).empty());
}

TEST_CASE("a fall taken is the taker's to its end", "[outcomes]")
{
    FallOutcomes outcomes;
    Look(outcomes, {DownOurs(kLydia)}, 0.0);
    REQUIRE(outcomes.Take(kLydia, false, 0.0));
    REQUIRE_FALSE(outcomes.Take(kLydia, false, 0.0)); // once
    REQUIRE(outcomes.Taken(kLydia));
    REQUIRE_FALSE(outcomes.Ours(kLydia));
    // Still lying: nobody of ours goes to them, and nothing is said.
    REQUIRE(Look(outcomes, {DownOurs(kLydia)}, 1.0).empty());
    REQUIRE(Look(outcomes, {DownTheirs(kLydia)}, 1.5).empty());
    REQUIRE(outcomes.Taken(kLydia));
    // Up by the taker's doing: no Rose; the next fall is ours again.
    REQUIRE(Look(outcomes, {Up(kLydia)}, 2.0).empty());
    REQUIRE_FALSE(outcomes.Taken(kLydia));
    const auto news = Look(outcomes, {DownOurs(kLydia)}, 3.0);
    REQUIRE(news.size() == 1);
    REQUIRE(news[0].kind == FallNews::Kind::Fell);
}

TEST_CASE("a take of one not down by us, or dead, is not taken", "[outcomes]")
{
    FallOutcomes outcomes;
    REQUIRE_FALSE(outcomes.Take(kLydia, false, 0.0));
    Look(outcomes, {DownTheirs(kLydia)}, 0.0);
    REQUIRE_FALSE(outcomes.Take(kLydia, false, 0.0));
    Look(outcomes, {DownOurs(kLydia)}, 1.0);
    Look(outcomes, {Dead(kLydia)}, 2.0);
    REQUIRE_FALSE(outcomes.Take(kLydia, false, 0.0)); // the kill came first
    REQUIRE_FALSE(outcomes.Taken(kLydia));
}

TEST_CASE("a take as they fall, before any look told of it", "[outcomes]")
{
    FallOutcomes outcomes;
    REQUIRE(outcomes.Take(kLydia, true, 0.0));
    REQUIRE(outcomes.Taken(kLydia));
    REQUIRE_FALSE(outcomes.Pending());
    // No Fell for it, and no Rose.
    REQUIRE(Look(outcomes, {DownOurs(kLydia)}, 0.5).empty());
    REQUIRE(Look(outcomes, {Up(kLydia)}, 5.0).empty());
    REQUIRE(outcomes.Empty());
}

TEST_CASE("a taken one out of the look is still taken when back", "[outcomes]")
{
    FallOutcomes outcomes;
    Look(outcomes, {DownOurs(kLydia)}, 0.0);
    REQUIRE(outcomes.Take(kLydia, false, 0.0));
    REQUIRE(Look(outcomes, {}, 1.0).empty()); // the player walked off
    REQUIRE(outcomes.Taken(kLydia));
    // Back, still lying in the engine's bleedout: not ours, no second Fell.
    REQUIRE(Look(outcomes, {DownOurs(kLydia)}, 30.0).empty());
    REQUIRE(outcomes.Taken(kLydia));
}

TEST_CASE("a new bleedout ends a taken fall no look saw end", "[outcomes]")
{
    FallOutcomes outcomes;
    Look(outcomes, {DownOurs(kLydia)}, 0.0);
    REQUIRE(outcomes.Take(kLydia, false, 0.0));
    // Stood up and fell again between two looks (or with the tick asleep):
    // every look saw her lying. The engine's word that she went down again
    // ends the taken fall.
    REQUIRE(Look(outcomes, {DownOurs(kLydia)}, 5.0).empty());
    REQUIRE(outcomes.FellAgain(kLydia));
    REQUIRE_FALSE(outcomes.Taken(kLydia));
    // The new fall is ours: told, and helped.
    const auto news = Look(outcomes, {DownOurs(kLydia)}, 5.5);
    REQUIRE(news.size() == 1);
    REQUIRE(news[0].kind == FallNews::Kind::Fell);
    REQUIRE(outcomes.Ours(kLydia));
}

TEST_CASE("a new bleedout leaves alone a fall not taken, and one never seen", "[outcomes]")
{
    FallOutcomes outcomes;
    REQUIRE_FALSE(outcomes.FellAgain(kLydia));
    Look(outcomes, {DownOurs(kLydia)}, 0.0);
    REQUIRE_FALSE(outcomes.FellAgain(kLydia));
    REQUIRE(outcomes.Ours(kLydia));
}

TEST_CASE("pending is a fall of ours not taken", "[outcomes]")
{
    FallOutcomes outcomes;
    REQUIRE_FALSE(outcomes.Pending());
    Look(outcomes, {DownOurs(kLydia), DownOurs(kPlayer)}, 0.0);
    REQUIRE(outcomes.Pending());
    outcomes.Take(kLydia, false, 0.0);
    REQUIRE(outcomes.Pending());
    outcomes.End(kPlayer);
    REQUIRE_FALSE(outcomes.Pending());
    REQUIRE_FALSE(outcomes.Empty());
}

TEST_CASE("a taken one who dies is forgotten", "[outcomes]")
{
    FallOutcomes outcomes;
    Look(outcomes, {DownOurs(kLydia)}, 0.0);
    outcomes.Take(kLydia, false, 0.0);
    REQUIRE(Look(outcomes, {Dead(kLydia)}, 1.0).empty());
    REQUIRE(outcomes.Empty());
}

TEST_CASE("two at once, each their own", "[outcomes]")
{
    FallOutcomes outcomes;
    auto news = Look(outcomes, {DownOurs(kPlayer), DownOurs(kLydia)}, 0.0);
    REQUIRE(news.size() == 2);
    outcomes.Note(kPlayer, RoseHow::Won);
    news = Look(outcomes, {Up(kPlayer), DownOurs(kLydia)}, 5.0);
    REQUIRE(news.size() == 1);
    REQUIRE(news[0].id == kPlayer);
    REQUIRE(news[0].how == RoseHow::Won);
    REQUIRE(outcomes.Ours(kLydia));
}

TEST_CASE("the player's fall lost: no Rose after the defeat", "[outcomes]")
{
    FallOutcomes outcomes;
    Look(outcomes, {DownOurs(kPlayer)}, 0.0);
    outcomes.End(kPlayer);
    // Healed in the second of the death, before the next look: nothing more
    // is said of that fall.
    REQUIRE(Look(outcomes, {Up(kPlayer)}, 1.0).empty());
    // While they die the fall is not ours (game/Outcomes.cpp looks so).
    Look(outcomes, {DownOurs(kPlayer)}, 2.0);
    outcomes.End(kPlayer);
    REQUIRE(Look(outcomes, {DownTheirs(kPlayer)}, 3.0).empty());
    REQUIRE(Look(outcomes, {Dead(kPlayer)}, 4.0).empty());
}

TEST_CASE("a load forgets every fall", "[outcomes]")
{
    FallOutcomes outcomes;
    Look(outcomes, {DownOurs(kLydia)}, 0.0);
    outcomes.Forget();
    REQUIRE(outcomes.Empty());
    // Still lying after the load: a fall of this game, told anew.
    const auto news = Look(outcomes, {DownOurs(kLydia)}, 1.0);
    REQUIRE(news.size() == 1);
    REQUIRE(news[0].kind == FallNews::Kind::Fell);
}
