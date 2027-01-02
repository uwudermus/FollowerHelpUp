#include "core/Falls.h"
#include "core/SaveData.h"

#include <catch2/catch_test_macros.hpp>

using namespace fhu;

TEST_CASE("falls: gold turns red after 30 s alone, red ends after 40 s more")
{
    const Settings s;
    FallClock c = BeginFall(FallStage::Gold, s);
    for (int i = 0; i < 59; ++i)
        REQUIRE(StepFall(c, 0.5, false, s) == FallEvent::None);
    REQUIRE(StepFall(c, 0.5, false, s) == FallEvent::TurnedRed);
    REQUIRE(c.stage == FallStage::Red);
    REQUIRE(c.left == 40.0);
    for (int i = 0; i < 79; ++i)
        REQUIRE(StepFall(c, 0.5, false, s) == FallEvent::None);
    REQUIRE(StepFall(c, 0.5, false, s) == FallEvent::Expired);
}

TEST_CASE("falls: the clock waits while somebody is by them")
{
    const Settings s;
    FallClock c = BeginFall(FallStage::Red, s);
    (void)StepFall(c, 10.0, false, s);
    for (int i = 0; i < 1000; ++i)
        REQUIRE(StepFall(c, 0.5, true, s) == FallEvent::None);
    REQUIRE(c.left == 30.0);
}

TEST_CASE("falls: a shorter time set in the menu counts at once")
{
    Settings s;
    FallClock c = BeginFall(FallStage::Red, s);
    s.redSeconds = 20.0;
    (void)StepFall(c, 1.0, false, s);
    REQUIRE(c.left == 19.0);
}

TEST_CASE("falls: the chance grows with the wounds, and the first fall is never red")
{
    const Settings s;
    REQUIRE(FaintChance(0, s) == 0.0f);
    REQUIRE_FALSE(Faints(0, 0.0f, s));
    REQUIRE(FaintChance(1, s) == 25.0f);
    REQUIRE(FaintChance(2, s) == 45.0f);
    REQUIRE(FaintChance(3, s) == 65.0f);
    REQUIRE(FaintChance(9, s) == 65.0f);
    REQUIRE(Faints(1, 24.9f, s));
    REQUIRE_FALSE(Faints(1, 25.0f, s));
}

TEST_CASE("wounds: they add up, stop at the cap, and each heals at its own hour")
{
    const Settings s;
    Wounds w;
    w.Add("Lydia", "Lydia", 100.0, s);
    w.Add("Lydia", "Lydia", 105.0, s);
    REQUIRE(w.Count("Lydia") == 2);
    REQUIRE(w.Total("Lydia", 200.0f, s) == 50.0f);
    REQUIRE(w.Total("Lydia", 80.0f, s) == 40.0f); // the cap: half
    REQUIRE(w.Total("Uthgerd", 200.0f, s) == 0.0f);
    REQUIRE(w.NextHeals("Lydia", 110.0) == 2.0);
    REQUIRE_FALSE(w.Expire(111.9));
    REQUIRE(w.Expire(112.0));
    REQUIRE(w.Count("Lydia") == 1);
    REQUIRE(w.Expire(200.0));
    REQUIRE(w.Empty());
}

TEST_CASE("wounds: in percent")
{
    Settings s;
    s.woundIsPercent = true;
    s.woundHealth = 10.0f;
    Wounds w;
    w.Add("a", "a", 0.0, s);
    REQUIRE(w.Total("a", 600.0f, s) == 60.0f);
}

TEST_CASE("wounds: through a save and back; what cannot be read is carried")
{
    const Settings s;
    Wounds w;
    w.Add("Skyrim.esm|0A2C94", "Lydia \xF1", 5.0, s); // not UTF-8
    const auto records = WriteSave(Distances{}, {}, w);
    REQUIRE(records.size() == 1);
    REQUIRE(ReadSave(records).wounds.Count("Skyrim.esm|0A2C94") == 1);
    REQUIRE(WriteSave(Distances{}, {}).empty());

    const std::vector<SaveRecord> broken{{kWoundsTag, kWoundsVersion, "{nope"}, {kWoundsTag, 7, "[]"}};
    const LoadedSave loaded = ReadSave(broken);
    REQUIRE(loaded.wounds.Empty());
    REQUIRE(loaded.carried == broken);
}

TEST_CASE("falls: a potion or a spell is told from slow regeneration")
{
    REQUIRE(WasHealed(-20.0f, 5.0f, 200.0f));
    REQUIRE_FALSE(WasHealed(-20.0f, -8.0f, 200.0f));
    REQUIRE_FALSE(WasHealed(-20.0f, -18.0f, 200.0f));
    REQUIRE_FALSE(WasHealed(0.0f, 9.0f, 600.0f));
}

TEST_CASE("falls: what the menu sets is kept in the balance file and read back")
{
    Settings menu;
    menu.downStages = false;
    menu.goldSeconds = 45.0;
    menu.redSeconds = 90.0;
    menu.redHoldSeconds = 7.5;
    menu.woundHealth = 10.0f;
    menu.woundIsPercent = true;
    menu.woundHours = 24.0;
    menu.woundCapPercent = 60.0f;
    menu.faintPercent1 = 5.0f;
    menu.faintPercent2 = 6.0f;
    menu.faintPercent3 = 7.0f;
    menu.followersDie = false;
    menu.ragdoll = false;
    menu.ringSizePercent = 140.0f;
    menu.holdToHelp = false;
    menu.crawlAway = false;
    menu.standAfterFight = true;
    menu.goldHoldSeconds = 4.0;
    menu.downHealthPercent = 55.0f;
    menu.playerFall = false;
    menu.selfRevive = false;
    menu.selfReviveSeconds = 6.0;
    menu.selfReviveHealthPercent = 40.0f;
    menu.dockCorner = 2;
    menu.dockXPercent = 7.0f;
    menu.dockYPercent = 20.0f;
    menu.dockSizePercent = 90.0f;
    Settings kept;
    CopyBalance(kept, menu);
    REQUIRE(kept == menu);
    std::vector<std::string> notes;
    REQUIRE(ParseBalanceOver(Settings{}, WithBalance("", menu), notes) == menu);
    REQUIRE(notes.empty());
}
