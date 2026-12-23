// Falls other mods tell us of over the API (core/Partners.h).
#include "core/Partners.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>

using namespace fhu;

namespace
{
const auto nobodyHelps = [](ActorId) { return false; };
const auto somebodyHelps = [](ActorId) { return true; };
} // namespace

TEST_CASE("names are the same whatever their case", "[partners]")
{
    // The game's string pool may hand a name back in another's letters.
    REQUIRE(SameName("My Defeat Mod", "my defeat mod"));
    REQUIRE_FALSE(SameName("My Defeat Mod", "My Defeat"));
    REQUIRE(SameName("", ""));
}

TEST_CASE("down, and up by the one who said so", "[partners]")
{
    PartnerFalls falls;
    REQUIRE(falls.Of(0x14) == nullptr);
    REQUIRE(falls.Down(0x14, "One", 30.0f) == PartnerFalls::Heard::New);
    REQUIRE(falls.Of(0x14)->mod == "One");
    REQUIRE_FALSE(falls.SaidUp(0x14));
    // Somebody else's word is none.
    REQUIRE_FALSE(falls.Up(0x14, "Two"));
    REQUIRE_FALSE(falls.Lost(0x14, "Two"));
    REQUIRE(falls.Of(0x14) != nullptr);
    REQUIRE(falls.Up(0x14, "ONE"));
    REQUIRE(falls.Of(0x14) == nullptr);
    REQUIRE(falls.SaidUp(0x14));
    // Up said of one who is not down.
    REQUIRE_FALSE(falls.Up(0x14, "One"));
    REQUIRE_FALSE(falls.Up(0x15, "One"));
}

TEST_CASE("lost is no up", "[partners]")
{
    PartnerFalls falls;
    falls.Down(0x14, "One", 30.0f);
    REQUIRE(falls.Lost(0x14, "One"));
    REQUIRE(falls.Of(0x14) == nullptr);
    REQUIRE_FALSE(falls.SaidUp(0x14));
}

TEST_CASE("a new fall forgets the up of the last one", "[partners]")
{
    PartnerFalls falls;
    falls.Down(0x14, "One", 30.0f);
    falls.Up(0x14, "One");
    falls.Down(0x14, "One", 30.0f);
    REQUIRE_FALSE(falls.SaidUp(0x14));
    REQUIRE_FALSE(falls.Of(0x14)->asked);
}

TEST_CASE("the player and followers side by side", "[partners]")
{
    PartnerFalls falls;
    falls.Down(0x14, "One", 30.0f);
    falls.Down(0xA2C94, "One", 30.0f);
    REQUIRE(falls.Ids() == std::vector<ActorId>{0x14, 0xA2C94});
    REQUIRE(falls.Up(0xA2C94, "One"));
    REQUIRE(falls.Of(0x14) != nullptr);
    falls.Forget(0x14);
    REQUIRE(falls.Empty());
}

TEST_CASE("another mod's later word takes them over", "[partners]")
{
    PartnerFalls falls;
    falls.Down(0x14, "One", 30.0f);
    falls.Asked(0x14);
    falls.Tell(0x14, HelpState::By);
    REQUIRE(falls.Down(0x14, "Two", 30.0f) == PartnerFalls::Heard::TakenOver);
    REQUIRE(falls.Of(0x14)->mod == "Two");
    REQUIRE_FALSE(falls.Of(0x14)->asked);
    REQUIRE(falls.Tell(0x14, HelpState::By)); // not told to the new one yet
    REQUIRE_FALSE(falls.Up(0x14, "One"));
}

TEST_CASE("silence past its seconds is up", "[partners]")
{
    PartnerFalls falls;
    falls.Down(0x14, "One", 3.0f);
    REQUIRE(falls.Step(2.0, nobodyHelps).empty());
    // Said again: the seconds begin anew.
    REQUIRE(falls.Down(0x14, "One", 3.0f) == PartnerFalls::Heard::Again);
    REQUIRE(falls.Step(2.0, nobodyHelps).empty());
    const auto silent = falls.Step(2.0, nobodyHelps);
    REQUIRE(silent.size() == 1);
    REQUIRE(silent[0].id == 0x14);
    REQUIRE_FALSE(silent[0].asked);
    REQUIRE(falls.Empty());
    REQUIRE_FALSE(falls.SaidUp(0x14));
}

TEST_CASE("no seconds given, or none that can be read: ten", "[partners]")
{
    for (const float seconds : {0.0f, -5.0f, std::numeric_limits<float>::quiet_NaN()})
    {
        PartnerFalls falls;
        falls.Down(0x14, "One", seconds);
        REQUIRE(falls.Step(9.5, nobodyHelps).empty());
        REQUIRE(falls.Step(1.0, nobodyHelps).size() == 1);
    }
}

TEST_CASE("the seconds stand still while they are helped", "[partners]")
{
    PartnerFalls falls;
    falls.Down(0x14, "One", 3.0f);
    REQUIRE(falls.Step(30.0, somebodyHelps).empty());
    REQUIRE(falls.Step(2.5, nobodyHelps).empty());
    REQUIRE(falls.Step(1.0, nobodyHelps).size() == 1);
}

TEST_CASE("asked to raise and silent: forgotten after ten seconds", "[partners]")
{
    PartnerFalls falls;
    falls.Down(0x14, "One", 3.0f);
    falls.Asked(0x14);
    REQUIRE(falls.Of(0x14)->asked);
    // Its own seconds do not cut the wait, and "down" said again does not undo the asking.
    REQUIRE(falls.Step(5.0, nobodyHelps).empty());
    REQUIRE(falls.Down(0x14, "One", 60.0f) == PartnerFalls::Heard::Again);
    REQUIRE(falls.Of(0x14)->asked);
    // A helper still by them in the animation's wait does not hold it up.
    const auto silent = falls.Step(5.0, somebodyHelps);
    REQUIRE(silent.size() == 1);
    REQUIRE(silent[0].asked);
    // Another "down" brings it back.
    REQUIRE(falls.Down(0x14, "One", 60.0f) == PartnerFalls::Heard::New);
}

TEST_CASE("a late up is an up all the same", "[partners]")
{
    PartnerFalls falls;
    falls.Down(0x14, "One", 30.0f);
    falls.Asked(0x14);
    REQUIRE(falls.Step(4.0, nobodyHelps).empty());
    REQUIRE(falls.Up(0x14, "One"));
    REQUIRE(falls.SaidUp(0x14));
}

TEST_CASE("the help is told once for each change", "[partners]")
{
    PartnerFalls falls;
    REQUIRE_FALSE(falls.Tell(0x14, HelpState::OnTheWay)); // nobody's
    falls.Down(0x14, "One", 30.0f);
    REQUIRE_FALSE(falls.Tell(0x14, HelpState::Nobody)); // so it is at the start
    REQUIRE(falls.Tell(0x14, HelpState::OnTheWay));
    REQUIRE_FALSE(falls.Tell(0x14, HelpState::OnTheWay));
    falls.Down(0x14, "One", 30.0f);
    REQUIRE_FALSE(falls.Tell(0x14, HelpState::OnTheWay));
    REQUIRE(falls.Tell(0x14, HelpState::By));
    REQUIRE(falls.Tell(0x14, HelpState::Nobody));
}

TEST_CASE("however it ended, they are nobody's until seen on their feet", "[partners]")
{
    // Still in the engine's bleedout for a while after the mod's last word, or
    // for long: that must not read as a new fall of the engine's.
    PartnerFalls falls;
    falls.Down(0x14, "One", 30.0f);
    REQUIRE_FALSE(falls.Over(0x14));
    falls.Lost(0x14, "One");
    REQUIRE(falls.Over(0x14));
    falls.SeenUp(0x14);
    REQUIRE_FALSE(falls.Over(0x14));

    falls.Down(0x14, "One", 30.0f);
    falls.Up(0x14, "One");
    REQUIRE(falls.Over(0x14));
    REQUIRE(falls.SaidUp(0x14));

    falls.Down(0x14, "One", 3.0f);
    REQUIRE_FALSE(falls.Over(0x14)); // down again by its word
    REQUIRE(falls.Step(4.0, nobodyHelps).size() == 1);
    REQUIRE(falls.Over(0x14));
    falls.SeenUp(0x14);
    falls.SeenUp(0x14);
    REQUIRE_FALSE(falls.Over(0x14));

    // Not taken from the start (our own fall has them): nothing is over.
    falls.Down(0x14, "One", 3.0f);
    falls.Forget(0x14);
    REQUIRE_FALSE(falls.Over(0x14));
}

TEST_CASE("a load forgets it all", "[partners]")
{
    PartnerFalls falls;
    falls.Down(0x14, "One", 30.0f);
    falls.Up(0x14, "One");
    falls.Down(0x15, "One", 30.0f);
    falls.Clear();
    REQUIRE(falls.Empty());
    REQUIRE_FALSE(falls.Over(0x14));
    REQUIRE_FALSE(falls.SaidUp(0x14));
}

TEST_CASE("a mod that answered too late is remembered until it answers in time", "[partners]")
{
    SlowMods slow;
    REQUIRE_FALSE(slow.Slow("One"));
    slow.Note("One", true);
    REQUIRE(slow.Slow("one"));
    REQUIRE_FALSE(slow.Slow("Two"));
    slow.Note("ONE", true);
    slow.Note("one", false);
    REQUIRE_FALSE(slow.Slow("One"));
}
