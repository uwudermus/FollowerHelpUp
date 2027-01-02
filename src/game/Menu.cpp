#include "game/Menu.h"

#include "core/Distances.h"
#include "core/Keys.h"
#include "core/OwnFall.h"
#include "core/Presets.h"
#include "game/DownCamera.h"
#include "game/Falls.h"
#include "game/PlayerFall.h"
#include "game/Glow.h"
#include "game/HelpUp.h"
#include "game/HelpUpPair.h"
#include "game/Log.h"
#include "game/MenuPaint.h"
#include "game/OwnFall.h"
#include "game/Partners.h"
#include "game/PlayerDown.h"
#include "game/RunOrder.h"
#include "game/Settings.h"
#include "game/State.h"
#include "game/Tick.h"

#include <SKSEMenuFramework.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fhu::game
{

namespace
{

namespace Im = ImGuiMCP;
namespace icon = paint::icon;
using paint::Column;
using paint::Page;

// In place of every page while the ini has the mod off.
bool ModOff(Page &page)
{
    if (CurrentSettings().enabled)
        return false;
    page.Words(page.all, "Disabled in FollowerHelpUp.ini.");
    return true;
}

// The balance as the page has it, written to the menu's balance file,
// FollowerHelpUp_Balance.ini, and taken by the mod (game/Settings.h). What is
// being dragged is kept apart until the slider is let go, so that a drag is
// one write.
Settings g_balanceEdit;
bool g_balanceDirty = false;

// What a write that failed adds to its line in the log.
const char *Kept(bool wrote)
{
    return wrote ? "" : " (NOT written to FollowerHelpUp_Balance.ini)";
}

const char *NameOf(Difficulty difficulty)
{
    switch (difficulty)
    {
    case Difficulty::Easy:
        return "Easy";
    case Difficulty::Normal:
        return "Normal";
    case Difficulty::Hard:
        return "Hard";
    }
    return "";
}

void KeepBalance()
{
    const Settings &b = g_balanceEdit;
    g_balanceDirty = false;
    const bool wrote = SaveBalance(b);
    ApplyBalance();
    const auto difficulty = DifficultyOf(b);
    log::info("menu: balance ({}) -- {:.1f} s by the fallen, {:.0f}% health, {:.0f}% stamina, cover {:.0f}%, too hurt "
              "under {:.0f}%, rest {:.1f} s, helped up {} time(s) a fight (0: no limit), nobody's help {}, the fallen "
              "player waits {:.1f} s{}",
              difficulty ? NameOf(*difficulty) : "Custom", b.holdSeconds, b.raiseHealthPercent, b.staminaCostPercent,
              b.coverPercent, b.retreatHealthPercent, b.restSeconds,
              b.raisesPerFight, b.stayDown ? "stays down" : "gets up alone", b.fallWaitSeconds, Kept(wrote));
}

// Whether the own fall can be had at all: with a defeat mod there it cannot,
// and its waiting time is not shown.
bool OwnFallCanBe()
{
    return !AnyDefeatModLoaded() && !AnyDeathModPresent();
}

std::string Seconds(double seconds)
{
    // 3 s, 2.5 s.
    return fmt::format("{:g} s", seconds);
}

std::string Percent(float percent)
{
    return fmt::format("{:.0f}%", percent);
}

std::string TimesPerFight(int times)
{
    return times <= 0 ? "No limit" : times == 1 ? "Once" : times == 2 ? "Twice" : fmt::format("{} times", times);
}

// The three difficulties, and under them what the one picked, or the
// player's own numbers, come to.
void DifficultyPart(Page &page)
{
    static constexpr std::array<Page::Card, kDifficulties.size()> kCards{{
        {icon::kFeather, "Easy", "Help comes fast and often"},
        {icon::kScales, "Normal", "The balance we recommend"},
        {icon::kSkull, "Hard", "Every fall can be the last"},
    }};
    page.Section(page.all, icon::kGauge, "DIFFICULTY");
    Settings &b = g_balanceEdit;
    const auto now = DifficultyOf(b);
    const int clicked = page.Cards(kCards, now ? static_cast<int>(*now) : -1);
    if (clicked >= 0)
    {
        b = WithDifficulty(b, kDifficulties[static_cast<std::size_t>(clicked)]);
        KeepBalance();
    }

    std::vector<std::pair<std::string, std::string>> figures{
        {Seconds(b.holdSeconds), "to help up"},
        {Percent(b.raiseHealthPercent), "health after"},
        {Percent(b.staminaCostPercent), "stamina cost"},
        {TimesPerFight(b.raisesPerFight), b.raisesPerFight > 0 ? "per fight" : "on help"},
    };
    if (OwnFallCanBe())
        figures.emplace_back(Seconds(b.fallWaitSeconds), "you wait for help");
    page.Figures(figures);
}

// A list of keys by name; true when another is picked.
bool KeyChoice(Page &page, const char *id, std::span<const NamedKey> keys, int &code)
{
    std::string shown{keys.front().name};
    for (const NamedKey &key : keys)
        if (key.code == code)
            shown = key.name;
    bool picked = false;
    if (page.BeginList(id, shown.c_str()))
    {
        const int was = code;
        for (const NamedKey &key : keys)
        {
            if (Im::Selectable(std::string{key.name}.c_str(), key.code == was) && key.code != was)
            {
                code = key.code;
                picked = true;
            }
            // The list opens at the one that is set.
            if (key.code == was)
                Im::SetItemDefaultFocus();
        }
        page.EndList();
    }
    return picked;
}

// What the player presses once the ring is full. Kept for every save, with
// the balance (core/Settings.h).
void KeyRow(Page &page, Column &column)
{
    page.ListRow(column, "Key to help up", "What you press once the ring is full: on the keyboard, and on a gamepad.",
                 2);
    Settings changed = CurrentSettings();
    const bool key = KeyChoice(page, "##key", Keys(), changed.helpKey);
    const bool button = KeyChoice(page, "##button", Buttons(), changed.helpButton);
    if (!key && !button)
        return;
    const bool wrote = SaveBalance(changed);
    ApplyBalance();
    log::info("menu: the key to help up: {}, on a gamepad {}{}", KeyName(changed.helpKey),
              ButtonName(changed.helpButton), Kept(wrote));
}

void HelpPart(Page &page, Column &column)
{
    page.Section(column, icon::kHands, "HELP");
    // Shown only with a supported defeat mod, or one that speaks the API: without
    // one the player is never down, and the switch would do nothing (what to set
    // in it: Status).
    if (AnyDefeatModLoaded() || AnyPartnerMod())
    {
        bool &helpPlayer = CurrentDistances().helpPlayer;
        if (page.Switch(column, "Followers help you up",
                        "When your defeat mod knocks you down. See Status for the settings it needs.", helpPlayer))
            log::info("menu: followers help the player up: {}", helpPlayer ? "on" : "off");
    }
    // The mod's own fall (game/OwnFall.h), on unless switched off. With a
    // death-alternative mod it knows of, greyed out: that mod decides what a
    // fall is.
    if (AnyDeathModPresent())
    {
        bool off = false;
        (void)page.Switch(column, "Fall instead of dying", "Disabled: another defeat mod detected.", off, false);
    }
    // After a load that failed the switch stays off until a game is loaded: no
    // box that would show the save's choice.
    else if (!OwnFallLoadUnfinished())
    {
        bool &ownFall = CurrentDistances().ownFall;
        if (page.Switch(column, "Fall instead of dying",
                        "A killing blow in combat knocks you down instead. Followers will try to help you up.",
                        ownFall))
        {
            SetOwnFallSwitch(ownFall);
            log::info("menu: the player's own fall: {}", ownFall ? "on" : "off");
        }
    }
    bool &playerHelps = CurrentDistances().playerHelps;
    if (page.Switch(column, "Helping hand", "Stand next to a downed follower until the ring fills. Costs stamina.",
                    playerHelps))
        log::info("menu: the player helps followers up: {}", playerHelps ? "on" : "off");
    const PairsFound found = WhatPairsFound();
    if (CurrentSettings().animations && found.injector && found.gameFits && !found.givenUp)
        KeyRow(page, column);
}

void DistancePart(Page &page, Column &column)
{
    page.Section(column, icon::kRunner, "RUN DISTANCE");
    const float iniDistance = CurrentSettings().defaultRunDistance;
    const std::vector<RosterRow> &roster = Roster();
    if (roster.empty())
        page.Words(column, "Your followers show up here when they are near you.");
    for (std::size_t i = 0; i < roster.size(); ++i)
    {
        const RosterRow &row = roster[i];
        const float distance = CurrentDistances().For(row.key, iniDistance);
        // The slider shows the distance as it is; a number typed into the
        // ini between two stops is not rounded until the slider is moved.
        int step = RunDistanceStep(distance);
        // By place in the list: two of the same follower (a console copy)
        // share a key.
        Im::PushID(static_cast<int>(i));
        const auto slid =
            page.Slider(column, row.name.c_str(), "How far this follower will run to help. Off: they don't help.",
                        step, 0, kRunDistanceSteps, RunDistanceMetres(distance));
        Im::PopID();
        if (slid.moved && RunDistanceAtStep(step) != distance)
            CurrentDistances().Set(row.key, row.name, RunDistanceAtStep(step));
        if (slid.done)
            log::info("menu: {} [{}] runs {} now", row.name, row.key,
                      RunDistanceLabel(CurrentDistances().For(row.key, iniDistance)));
    }
}

void LookPart(Page &page)
{
    page.Space(page.all, 10.0f);
    page.Section(page.all, icon::kEye, "LOOK");
    auto halves = page.Halves();
    Settings changed = CurrentSettings();
    if (page.Switch(halves.first, "Help-up animations",
                    "Plays an animation of the two when someone is helped up. Needs Animation Injector: see Status.",
                    changed.animations))
    {
        const bool wrote = SaveBalance(changed);
        ApplyBalance();
        log::info("menu: the help-up animations: {}{}", changed.animations ? "on" : "off", Kept(wrote));
    }
    bool &glow = CurrentDistances().glow;
    if (page.Switch(Page::Second(halves), "Help-up glow",
                    "The helper and the one being helped glow gold while the ring fills. Off by default.", glow))
    {
        SetGlowOn(glow);
        log::info("menu: help up glow: {}", glow ? "on" : "off");
    }
    page.Under(halves);
}

// A slider of whole percents. True once it is let go after a change.
bool PercentSlider(Page &page, Column &column, const char *label, const char *tip, float &value, int least, int most)
{
    int whole = static_cast<int>(std::lround(value));
    const auto slid = page.Slider(column, label, tip, whole, least, most, Percent(value));
    if (slid.moved && static_cast<float>(whole) != value)
    {
        value = static_cast<float>(whole);
        g_balanceDirty = true;
    }
    return slid.done;
}

// A slider of seconds, in halves or (`whole`) in whole seconds. True once it
// is let go after a change.
bool SecondsSlider(Page &page, Column &column, const char *label, const char *tip, double &value, double least,
                   double most, bool whole = false)
{
    const double per = whole ? 1.0 : 2.0;
    int stop = static_cast<int>(std::lround(value * per));
    const auto slid = page.Slider(column, label, tip, stop, static_cast<int>(std::lround(least * per)),
                                  static_cast<int>(std::lround(most * per)),
                                  whole ? fmt::format("{:.0f} s", value) : fmt::format("{:.1f} s", value));
    if (slid.moved && stop / per != value)
    {
        value = stop / per;
        g_balanceDirty = true;
    }
    return slid.done;
}

// Every number on its own, folded away until it is asked for.
void FineTunePart(Page &page)
{
    static bool open = false;
    Settings &b = g_balanceEdit;
    const auto now = DifficultyOf(b);
    page.Fold("Fine-tune the numbers", now ? fmt::format("Same as {}", NameOf(*now)) : "Custom", !now, open);
    if (!open)
        return;

    auto halves = page.Halves();
    Column &left = halves.first;
    Column &right = Page::Second(halves);
    bool done = false;
    done |= SecondsSlider(page, left, "Time to help up", "How long the helper must stay next to them.", b.holdSeconds,
                          0.5, 10.0);
    done |= PercentSlider(page, right, "Health after getting up", "Percent of their max health.",
                          b.raiseHealthPercent, 5, 90);
    done |= PercentSlider(page, left, "Stamina cost", "Percent of the helper's max stamina.", b.staminaCostPercent, 0,
                          100);
    done |= PercentSlider(page, right, "Damage healed while helping",
                          "Percent of the damage the helper takes that is healed back.", b.coverPercent, 0, 100);
    done |= PercentSlider(page, left, "Too hurt to help",
                          "Followers below this health won't help, and stop if they drop below it.",
                          b.retreatHealthPercent, 0, 90);
    done |= SecondsSlider(page, right, "Cooldown after a failed try",
                          "Before the same follower tries again. No cooldown when you're the one down.",
                          b.restSeconds, 0.0, 30.0);
    if (OwnFallCanBe())
        done |= SecondsSlider(page, left, "Time to wait for help",
                              "Fall instead of dying: how long you stay down before you die.", b.fallWaitSeconds, 5.0,
                              60.0, /*whole*/ true);
    const auto times =
        page.Slider(OwnFallCanBe() ? right : left, "Help-ups per fight",
                    "How many times each follower, and you, can be helped up in one fight.", b.raisesPerFight, 0, 10,
                    TimesPerFight(b.raisesPerFight));
    if (times.moved)
        g_balanceDirty = true;
    done |= times.done;
    if (page.Switch(OwnFallCanBe() ? left : right, "Downed followers stay down",
                    "They stay down until someone helps or heals them, or the fight ends. Off: they get up on "
                    "their own after a while.",
                    b.stayDown))
    {
        g_balanceDirty = true;
        done = true;
    }
    page.Under(halves);
    if (page.Button("Back to Normal"))
    {
        // The animations and their key are no part of it (core/Presets.h).
        b = WithDifficulty(b, Difficulty::Normal);
        g_balanceDirty = true;
        done = true;
    }
    if (done && g_balanceDirty)
        KeepBalance();
}

// Drawn by the framework on its own thread, every frame the page is open:
// it reads the followers the tick last saw (game/State.h) and never the
// game's actors. The state lock is held for the whole of it.
void __stdcall Render()
{
    // The page is being looked at: the tick, asleep unless someone is down,
    // takes one look so that the list below is who is with the player now.
    RouseTick();

    const auto lock = LockState();
    Page page;
    if (ModOff(page))
        return;
    // Nothing being dragged: what the mod runs on, which a load may have changed.
    if (!g_balanceDirty)
        g_balanceEdit = CurrentSettings();

    const std::size_t withYou = Roster().size();
    page.Title("FOLLOWER HELP UP", withYou == 0   ? std::string{"No followers with you"}
                                   : withYou == 1 ? std::string{"1 follower with you"}
                                               : fmt::format("{} followers with you", withYou));
    DifficultyPart(page);
    auto halves = page.Halves();
    HelpPart(page, halves.first);
    if (halves.second.w <= 0.0f)
        page.Space(halves.first, 10.0f);
    DistancePart(page, Page::Second(halves));
    page.Under(halves);
    LookPart(page);
    FineTunePart(page);
}

// Ultimo Aliento (core/Falls.h): the two stages of a fall, the wounds, the
// rings' corner and the flight on the knees.
void __stdcall RenderFalls()
{
    RouseTick();
    const auto lock = LockState();
    Page page;
    if (ModOff(page))
        return;
    if (!g_balanceDirty)
        g_balanceEdit = CurrentSettings();
    page.Title("ÚLTIMO ALIENTO", "Caída, inconsciencia y muerte");
    if (OtherDeathTimer())
    {
        page.Words(page.all, "Death Timer está instalado: desactívalo para usar las dos fases.");
        return;
    }
    Settings &b = g_balanceEdit;
    bool done = false;
    const auto sw = [&](Column &c, const char *label, const char *tip, bool &v) {
        if (page.Switch(c, label, tip, v))
            done = g_balanceDirty = true;
    };
    sw(page.all, "Dos fases de caída", "Apagado: funciona como el Follower Help Up original.", b.downStages);
    if (b.downStages)
    {
        auto halves = page.Halves();
        Column &left = halves.first;
        Column &right = Page::Second(halves);
        page.Section(left, nullptr, "Tiempos");
        done |= SecondsSlider(page, left, "Aro dorado", "Sin ayuda: después cae inconsciente.", b.goldSeconds, 5.0, 180.0, true);
        done |= SecondsSlider(page, left, "Aro rojo", "Inconsciente sin ayuda: después muere.", b.redSeconds, 10.0, 300.0, true);
        done |= SecondsSlider(page, left, "Levantar de rodillas", "Tiempo de ayuda en el aro dorado.", b.goldHoldSeconds, 0.5, 30.0);
        done |= SecondsSlider(page, left, "Levantar a un inconsciente", "Tiempo de ayuda en el aro rojo.", b.redHoldSeconds, 0.5, 30.0);
        done |= PercentSlider(page, left, "Vida al caer", "Si vuelve a 0 estando de rodillas, pasa al aro rojo.", b.downHealthPercent, 1, 100);
        sw(left, "Se levantan solos al acabar la pelea", "Apagado: hay que levantarlos aunque no haya enemigos.", b.standAfterFight);
        sw(left, "Los seguidores pueden morir", "Los esenciales (de misión) nunca mueren.", b.followersDie);
        sw(left, "Caer como un cuerpo", "Apagado: el inconsciente se queda de rodillas.", b.ragdoll);
        sw(left, "Levantar manteniendo la tecla", "Estilo Left 4 Dead: si sueltas, se pausa.", b.holdToHelp);
        sw(left, "Huir de rodillas", "En el aro dorado se arrastra hacia ti, lejos de los enemigos. Se detiene si lo atienden.", b.crawlAway);
        page.Section(right, nullptr, "Tú");
        if (OtherPlayerFall())
            page.Words(right, "Player Self Revive está instalado: desinstálalo para usar nuestra caída del jugador.");
        sw(right, "El jugador también cae", "Reemplaza a Player Self Revive. Después del aro rojo entra Shadow of Skyrim.", b.playerFall);
        sw(right, "Levantarse solo (aro dorado)", "Manteniendo la tecla de ayuda. Con el aro rojo hay que esperar a un seguidor.", b.selfRevive);
        done |= SecondsSlider(page, right, "Tiempo para levantarse solo", "", b.selfReviveSeconds, 0.5, 60.0);
        done |= PercentSlider(page, right, "Vida al levantarse solo", "", b.selfReviveHealthPercent, 5, 100);
        page.Section(right, nullptr, "Heridas");
        done |= PercentSlider(page, right, b.woundIsPercent ? "Vida máxima por caída (%)" : "Vida máxima por caída",
                              "Se acumula.", b.woundHealth, 0, b.woundIsPercent ? 50 : 200);
        sw(right, "En porcentaje", "Apagado: puntos de vida.", b.woundIsPercent);
        done |= PercentSlider(page, right, "Límite de vida perdida", "Entre todas las heridas.", b.woundCapPercent, 0, 90);
        done |= SecondsSlider(page, right, "Duración (horas de juego)", "", b.woundHours, 1.0, 168.0, true);
        done |= PercentSlider(page, right, "Inconsciente con 1 herida", "Probabilidad de caer directo al rojo.", b.faintPercent1, 0, 100);
        done |= PercentSlider(page, right, "Con 2 heridas", "", b.faintPercent2, 0, 100);
        done |= PercentSlider(page, right, "Con 3 o más", "", b.faintPercent3, 0, 100);
        page.Under(halves);
        auto look = page.Halves();
        Column &l2 = look.first;
        Column &r2 = Page::Second(look);
        page.Section(l2, nullptr, "Aros");
        done |= PercentSlider(page, l2, "Tamaño de los aros", "", b.ringSizePercent, 50, 250);
        done |= PercentSlider(page, l2, "Tamaño en la esquina", "Cuando no ves al caído.", b.dockSizePercent, 40, 150);
        static const char *const kCorners[] = {"Arriba izquierda", "Arriba derecha", "Abajo izquierda", "Abajo derecha"};
        page.ListRow(l2, "Esquina", "Donde va el aro de quien no ves.", 1);
        if (page.BeginList("##corner", kCorners[std::clamp(b.dockCorner, 0, 3)]))
        {
            for (int i = 0; i < 4; ++i)
                if (Im::Selectable(kCorners[i], i == b.dockCorner))
                {
                    b.dockCorner = i;
                    done = g_balanceDirty = true;
                }
            page.EndList();
        }
        done |= PercentSlider(page, r2, "Distancia al borde lateral", "", b.dockXPercent, 0, 40);
        done |= PercentSlider(page, r2, "Distancia arriba o abajo", "", b.dockYPercent, 0, 60);
        page.Under(look);
        page.Section(page.all, nullptr, "Heridas de tu grupo");
        const double hoursNow = GameHours();
        for (const RosterRow &row : Roster())
        {
            const int wounds = CurrentWounds().Count(row.key);
            page.Status(row.name, wounds > 0 ? fmt::format("{} herida(s), sana en {:.0f} h", wounds,
                                                           std::ceil(CurrentWounds().NextHeals(row.key, hoursNow)))
                                             : std::string{"Sin heridas"},
                        wounds == 0);
        }
    }
    if (done && g_balanceDirty)
        KeepBalance();
}

// What the mod found in this load order and how it is with each: what plays
// the animations, the supported defeat mods and Revenge and Respawn, then
// those that connect through the API. Mods it does not work with are not named.
void __stdcall RenderStatus()
{
    const auto lock = LockState();
    Page page;
    if (ModOff(page))
        return;
    page.Title("STATUS", "");

    page.Section(page.all, icon::kEye, "ANIMATIONS");
    // One line: what plays them, and whether it can (the log has the why).
    const PairsFound found = WhatPairsFound();
    const bool plays = found.injector && !found.tooOld && found.gameFits && !found.givenUp && found.filesMissing == 0;
    page.Status("Animation Injector",
                !found.injector ? "Not found"
                : found.tooOld  ? "Needs an update"
                : plays         ? "OK"
                                : "Not working",
                plays, found.injector ? "" : "Optional. Plays the help-up animations.");

    page.Space(page.all, 10.0f);
    page.Section(page.all, icon::kPuzzle, "WORKS WITH");
    bool any = false;
    const auto mod = [&](std::string_view name, const char *note = nullptr) {
        page.Status(name, "OK", true, note ? note : "");
        any = true;
    };
    for (const DefeatMod &defeat : SupportedDefeatMods())
        if (defeat.loaded)
            mod(defeat.name, defeat.advice);
    if (RevengeRespawnPaired())
        mod("Revenge and Respawn");
    // Those that speak the API (game/Partners.h): their falls, or the player's
    // fall taken.
    for (const std::string &partner : PartnerMods())
        mod(partner);
    if (!RevengeRespawnPaired())
        for (const std::string &taker : TakerMods())
            mod(taker);
    if (!any)
        page.Words(page.all, "No supported defeat mods found. You don't need one.");
}

} // namespace

void InstallMenu()
{
    // Required (README); still, without it the mod loads and carries on with the ini's distance.
    if (!SKSEMenuFramework::IsInstalled())
    {
        log::warn("menu: SKSE Menu Framework is not installed -- it is required: without it there is no settings "
                  "page, and nothing can be switched off in game");
        return;
    }
    SKSEMenuFramework::SetSection("Follower Help Up");
    SKSEMenuFramework::AddSectionItem("Settings", Render);
    SKSEMenuFramework::AddSectionItem("Último Aliento", RenderFalls);
    SKSEMenuFramework::AddSectionItem("Status", RenderStatus);
    log::info("menu: pages \"Follower Help Up / Settings\" and \"Status\" registered with SKSE Menu Framework");
}

} // namespace fhu::game
