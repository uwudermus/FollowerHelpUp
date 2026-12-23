// A run distance per follower: the player's own, where the menu set one, over
// the ini's (core/Distances.h). No Skyrim.

#include "core/Distances.h"
#include "core/SaveData.h"

#include <catch2/catch_test_macros.hpp>

#include <limits>
#include <string>

using namespace fhu;

TEST_CASE("a follower the menu has not touched runs as far as the ini says", "[distances]")
{
    const Distances d;
    REQUIRE_FALSE(d.Has("Skyrim.esm-A2C94"));
    REQUIRE(d.For("Skyrim.esm-A2C94", 1536.0f) == 1536.0f);
    // The ini changed between two loads: followed at once.
    REQUIRE(d.For("Skyrim.esm-A2C94", 800.0f) == 800.0f);
    REQUIRE(d.Entries().empty());
}

TEST_CASE("a distance set in the menu stands, whatever the ini says", "[distances]")
{
    Distances d;
    d.Set("Skyrim.esm-A2C94", "Lydia", 600.0f);

    REQUIRE(d.Has("Skyrim.esm-A2C94"));
    REQUIRE(d.For("Skyrim.esm-A2C94", 1536.0f) == 600.0f);
    REQUIRE(d.For("Skyrim.esm-A2C94", 0.0f) == 600.0f);
    // Everyone else is still the ini's.
    REQUIRE(d.For("Skyrim.esm-B9980", 1536.0f) == 1536.0f);
}

TEST_CASE("zero set in the menu is a choice, not nothing: this follower never helps", "[distances]")
{
    Distances d;
    d.Set("Skyrim.esm-A2C94", "Lydia", 0.0f);
    REQUIRE(d.Has("Skyrim.esm-A2C94"));
    REQUIRE(d.For("Skyrim.esm-A2C94", 1536.0f) == 0.0f);
}

TEST_CASE("a distance is held to what the slider offers", "[distances]")
{
    Distances d;
    d.Set("a", "A", -10.0f);
    d.Set("b", "B", 5000.0f);
    REQUIRE(d.For("a", 1536.0f) == 0.0f);
    REQUIRE(d.For("b", 1536.0f) == 3072.0f);
}

TEST_CASE("setting a follower's distance again replaces it and brings the name up to date", "[distances]")
{
    Distances d;
    d.Set("Skyrim.esm-A2C94", "Lydia", 600.0f);
    d.Set("Skyrim.esm-A2C94", "Lydia the Bold", 900.0f);

    REQUIRE(d.Entries().size() == 1);
    REQUIRE(d.Entries()[0].name == "Lydia the Bold");
    REQUIRE(d.Entries()[0].runDistance == 900.0f);
}

TEST_CASE("the entries are kept in the order of their keys; a follower no plugin defines is one of them", "[distances]")
{
    Distances d;
    d.Set("dynamic-FF000DE0", "Hired Thug", 300.0f);
    d.Set("Skyrim.esm-A2C94", "Lydia", 600.0f);
    d.Set("OrbOfDivines.esp-D62", "Lyssia", 1200.0f);

    REQUIRE(d.Entries().size() == 3);
    REQUIRE(d.Entries()[0].key == "OrbOfDivines.esp-D62");
    REQUIRE(d.Entries()[1].key == "Skyrim.esm-A2C94");
    REQUIRE(d.Entries()[2].key == "dynamic-FF000DE0");
    REQUIRE(d.For("dynamic-FF000DE0", 1536.0f) == 300.0f);

    d.Clear();
    REQUIRE(d.Entries().empty());
    REQUIRE(d.For("Skyrim.esm-A2C94", 1536.0f) == 1536.0f);
}

TEST_CASE("the distances go to JSON text and back unchanged", "[distances]")
{
    Distances d;
    d.Set("Skyrim.esm-A2C94", "Lydia", 600.0f);
    d.Set("dynamic-FF000DE0", "Hired \"Thug\"", 0.0f);

    const std::string json = DistancesToJson(d);
    const auto back = DistancesFromJson(json);
    REQUIRE(back.has_value());
    REQUIRE(back->Entries().size() == 2);
    REQUIRE(back->For("Skyrim.esm-A2C94", 1536.0f) == 600.0f);
    REQUIRE(back->For("dynamic-FF000DE0", 1536.0f) == 0.0f);
    REQUIRE(back->Entries()[1].name == "Hired \"Thug\"");
}

TEST_CASE("text that is not ours is not read, and nothing is thrown", "[distances]")
{
    REQUIRE_FALSE(DistancesFromJson("{").has_value());
    REQUIRE_FALSE(DistancesFromJson("").has_value());
    REQUIRE_FALSE(DistancesFromJson("[]").has_value());
    REQUIRE_FALSE(DistancesFromJson(R"({"followers": 7})").has_value());
    // No list at all: an empty set, which is what a save with no choices is.
    const auto empty = DistancesFromJson("{}");
    REQUIRE(empty.has_value());
    REQUIRE(empty->Entries().empty());
}

TEST_CASE("an entry that makes no sense is skipped; the ones beside it are kept", "[distances]")
{
    const auto read = DistancesFromJson(R"({"followers":[
        {"key":"Skyrim.esm-A2C94","name":"Lydia","runDistance":600},
        {"key":"Skyrim.esm-B9980","name":"Jenassa","runDistance":"far"},
        {"name":"Nobody","runDistance":100},
        {"key":"","name":"Empty","runDistance":100},
        7,
        {"key":"Skyrim.esm-1348C","runDistance":9000}
    ]})");
    REQUIRE(read.has_value());
    REQUIRE(read->Entries().size() == 2);
    REQUIRE(read->For("Skyrim.esm-A2C94", 1536.0f) == 600.0f);
    // No name is no reason to lose the choice; a number out of range is held.
    REQUIRE(read->For("Skyrim.esm-1348C", 1536.0f) == 3072.0f);
    REQUIRE_FALSE(read->Has("Skyrim.esm-B9980"));
}

TEST_CASE("the slider moves in steps of 64 units, from nothing to 3072", "[distances]")
{
    REQUIRE(kRunDistanceStep == 64.0f);
    REQUIRE(kRunDistanceSteps == 48);
    REQUIRE(RunDistanceAtStep(0) == 0.0f);
    REQUIRE(RunDistanceAtStep(24) == 1536.0f);
    REQUIRE(RunDistanceAtStep(48) == 3072.0f);
    // Out of the slider's range is held to its ends.
    REQUIRE(RunDistanceAtStep(-3) == 0.0f);
    REQUIRE(RunDistanceAtStep(90) == 3072.0f);

    REQUIRE(RunDistanceStep(0.0f) == 0);
    REQUIRE(RunDistanceStep(1536.0f) == 24);
    REQUIRE(RunDistanceStep(3072.0f) == 48);
    // A number typed into the ini between two steps sits on the nearer one.
    REQUIRE(RunDistanceStep(1500.0f) == 23);
    REQUIRE(RunDistanceStep(1510.0f) == 24);
    REQUIRE(RunDistanceStep(-50.0f) == 0);
    REQUIRE(RunDistanceStep(99999.0f) == 48);
    // A distance too small to be a step is still a distance: the slider must
    // not show it as off.
    REQUIRE(RunDistanceStep(20.0f) == 1);
}

TEST_CASE("on the page a distance reads in metres alone, and as Off at nothing", "[distances]")
{
    REQUIRE(RunDistanceMetres(0.0f) == "Off");
    REQUIRE(RunDistanceMetres(-5.0f) == "Off");
    REQUIRE(RunDistanceMetres(1536.0f) == "22 m");
    // The first stop is a distance, not nothing.
    REQUIRE(RunDistanceMetres(64.0f) == "1 m");
    REQUIRE(RunDistanceMetres(20.0f) == "1 m");
}

TEST_CASE("a distance reads in units and metres, and as Off at nothing", "[distances]")
{
    REQUIRE(RunDistanceLabel(0.0f) == "Off");
    REQUIRE(RunDistanceLabel(-5.0f) == "Off");
    REQUIRE(RunDistanceLabel(1536.0f) == "1536 (22 m)");
    REQUIRE(RunDistanceLabel(3072.0f) == "3072 (44 m)");
    REQUIRE(RunDistanceLabel(64.0f) == "64 (1 m)");
    // As typed into the ini, not as the nearest step.
    REQUIRE(RunDistanceLabel(1500.0f) == "1500 (21 m)");
    // The text is handed to the slider as its format: no per cent sign in it.
    REQUIRE(RunDistanceLabel(700.0f).find('%') == std::string::npos);
}

TEST_CASE("a follower gets a slider only while they are near the player", "[distances]")
{
    REQUIRE(kNearPlayerUnits == 4096.0f);
    REQUIRE(IsNearPlayer(0.0f));
    REQUIRE(IsNearPlayer(800.0f));
    REQUIRE(IsNearPlayer(4096.0f));
    // Told to wait down the road: in the loaded world, and not with the player.
    REQUIRE_FALSE(IsNearPlayer(4097.0f));
    REQUIRE_FALSE(IsNearPlayer(20000.0f));
    // Nowhere to be measured from is not near.
    REQUIRE_FALSE(IsNearPlayer(std::numeric_limits<float>::quiet_NaN()));
    REQUIRE_FALSE(IsNearPlayer(-1.0f));
}

TEST_CASE("whether followers help the player up is kept in the same record, on unless switched off", "[distances]")
{
    Distances distances;
    REQUIRE(distances.helpPlayer);
    distances.helpPlayer = false;
    const auto back = DistancesFromJson(DistancesToJson(distances));
    REQUIRE(back.has_value());
    REQUIRE_FALSE(back->helpPlayer);
    // A record from before the switch existed reads as on.
    REQUIRE(DistancesFromJson(R"({"followers":[]})")->helpPlayer);
    // Clearing the record (a load, a new game) puts it back on.
    distances.Clear();
    REQUIRE(distances.helpPlayer);
}

TEST_CASE("whether the player helps followers up is kept in the same record, on unless switched off", "[distances]")
{
    Distances distances;
    REQUIRE(distances.playerHelps);
    distances.playerHelps = false;
    REQUIRE_FALSE(DistancesFromJson(DistancesToJson(distances))->playerHelps);
    REQUIRE(DistancesFromJson(R"({"followers":[]})")->playerHelps);
    REQUIRE(WriteSave(distances, {}).size() == 1); // saved with no slider touched
    distances.Clear();
    REQUIRE(distances.playerHelps);
}

TEST_CASE("whether the player has the own fall is kept in the same record, on unless switched off", "[distances]")
{
    Distances distances;
    REQUIRE(distances.ownFall);
    REQUIRE(WriteSave(distances, {}).empty()); // the default: nothing to save
    distances.ownFall = false;
    REQUIRE_FALSE(DistancesFromJson(DistancesToJson(distances))->ownFall);
    REQUIRE(DistancesFromJson(R"({"followers":[]})")->ownFall);
    REQUIRE(WriteSave(distances, {}).size() == 1); // saved with no slider touched
    distances.Clear();
    REQUIRE(distances.ownFall);
}

TEST_CASE("the own fall's choice of a save before 0.5.0 is not kept: it was off by default then", "[distances]")
{
    // Until 0.5.0 the key was "ownFall" and off by default, so an "off" there
    // is no choice of the player's: the new default, on, is taken.
    REQUIRE(DistancesFromJson(R"({"followers":[],"ownFall":false})")->ownFall);
    REQUIRE(DistancesFromJson(R"({"followers":[],"ownFall":true})")->ownFall);
    REQUIRE_FALSE(DistancesFromJson(R"({"followers":[],"fallInsteadOfDying":false})")->ownFall);
}

TEST_CASE("whether followers glow is kept in the same record, off unless switched on", "[distances]")
{
    Distances distances;
    REQUIRE_FALSE(distances.glow);
    distances.glow = true;
    REQUIRE(DistancesFromJson(DistancesToJson(distances))->glow);
    REQUIRE_FALSE(DistancesFromJson(R"({"followers":[]})")->glow);
    REQUIRE(WriteSave(distances, {}).size() == 1); // saved with no slider touched
    distances.Clear();
    REQUIRE_FALSE(distances.glow);
}

TEST_CASE("the glow of a save before 0.6.0 is not kept: it was on by default then", "[distances]")
{
    REQUIRE_FALSE(DistancesFromJson(R"({"followers":[],"glow":true})")->glow);
    REQUIRE_FALSE(DistancesFromJson(R"({"followers":[],"glow":false})")->glow);
}
