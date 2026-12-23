#include "game/Menu.h"

#include "core/Distances.h"
#include "core/Keys.h"
#include "core/OwnFall.h"
#include "game/Falls.h"
#include "game/Glow.h"
#include "game/HelpUp.h"
#include "game/HelpUpPair.h"
#include "game/Log.h"
#include "game/OwnFall.h"
#include "game/PlayerDown.h"
#include "game/RunOrder.h"
#include "game/Settings.h"
#include "game/State.h"
#include "game/Tick.h"

#include <SKSEMenuFramework.h>

#include <cmath>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace fhu::game
{

namespace
{

namespace Im = ImGuiMCP;

// A grey line under a control, wrapped to the page.
void Note(const std::string &text)
{
    Im::PushTextWrapPos(0.0f);
    Im::TextDisabled("%s", text.c_str());
    Im::PopTextWrapPos();
}

// In place of every page while the ini has the mod off.
void ModOff()
{
    Im::TextWrapped("%s", "Follower Help Up is off. Set Enabled = true in FollowerHelpUp.ini and load a save.");
}

// A list of keys by name; true when another is picked.
bool KeyChoice(const char *label, std::span<const NamedKey> keys, int &code)
{
    int at = 0;
    for (std::size_t i = 0; i < keys.size(); ++i)
        if (keys[i].code == code)
            at = static_cast<int>(i);
    Im::SetNextItemWidth(Im::GetFontSize() * 8.0f);
    const std::string shown{keys[static_cast<std::size_t>(at)].name};
    bool picked = false;
    if (Im::BeginCombo(label, shown.c_str()))
    {
        for (const NamedKey &key : keys)
            if (Im::Selectable(std::string{key.name}.c_str(), key.code == code) && key.code != code)
            {
                code = key.code;
                picked = true;
            }
        Im::EndCombo();
    }
    return picked;
}

// What the player presses once the ring is full. Kept for every save, with
// the balance (core/Settings.h).
void KeyChoices()
{
    Settings changed = CurrentSettings();
    const bool key = KeyChoice("Key", Keys(), changed.helpKey);
    const bool button = KeyChoice("Gamepad button", Buttons(), changed.helpButton);
    if (changed.helpKey == 0 && changed.helpButton == 0)
        Note("No key: stand still by them for a second when the ring is full.");
    else
        Note("Press it when the ring is full. No animation in first person.");
    if (!key && !button)
        return;
    const bool wrote = SaveBalance(changed);
    ApplyBalance();
    log::info("menu: the key to help up: {}, on a gamepad {}{}", KeyName(changed.helpKey),
              ButtonName(changed.helpButton), wrote ? "" : " (NOT written to FollowerHelpUp_Balance.ini)");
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

    const float iniDistance = CurrentSettings().defaultRunDistance;
    const std::vector<RosterRow> &roster = Roster();

    if (!CurrentSettings().enabled)
    {
        ModOff();
        return;
    }

    // Shown only with a supported defeat mod: without one the player is never
    // down, and the switch would do nothing (what to set in it: Compatibility).
    if (AnyDefeatModLoaded())
    {
        bool helpPlayer = CurrentDistances().helpPlayer;
        if (Im::Checkbox("Followers help you up", &helpPlayer))
        {
            CurrentDistances().helpPlayer = helpPlayer;
            log::info("menu: followers help the player up: {}", helpPlayer ? "on" : "off");
        }
        Note("When your defeat mod puts you down. What to set in it: see Compatibility.");
    }
    // Without any death-alternative mod: the mod's own, off unless chosen
    // (game/OwnFall.h).
    else if (!AnyDeathModPresent())
    {
        // After a load that failed the switch stays off until a game is
        // loaded: said instead of a box that would show the save's choice.
        bool ownFall = CurrentDistances().ownFall;
        if (OwnFallLoadUnfinished())
            Note("Fall instead of dying: off until you load a game.");
        else if (Im::Checkbox("Fall instead of dying", &ownFall))
        {
            CurrentDistances().ownFall = ownFall;
            SetOwnFallSwitch(ownFall);
            log::info("menu: the player's own fall: {}", ownFall ? "on" : "off");
        }
        Note(fmt::format("A killing blow in a fight puts you down. You get up when a follower helps or heals you, or "
                         "the fight is won. No help for {:.0f} s: you die.",
                         CurrentSettings().fallWaitSeconds));
    }
    bool playerHelps = CurrentDistances().playerHelps;
    if (Im::Checkbox("You help followers up", &playerHelps))
    {
        CurrentDistances().playerHelps = playerHelps;
        log::info("menu: the player helps followers up: {}", playerHelps ? "on" : "off");
    }
    Note("Stand by them until the ring fills. Costs stamina.");
    bool glow = CurrentDistances().glow;
    if (Im::Checkbox("Help up glow", &glow))
    {
        CurrentDistances().glow = glow;
        SetGlowOn(glow);
        log::info("menu: help up glow: {}", glow ? "on" : "off");
    }
    Note("Helper and fallen glow gold while the ring fills.");
    Im::Separator();

    Im::TextUnformatted("Run distance");
    Note("How far each follower runs to help.");
    if (roster.empty())
        Im::TextUnformatted("No followers nearby.");

    for (std::size_t i = 0; i < roster.size(); ++i)
    {
        const RosterRow &row = roster[i];
        const float distance = CurrentDistances().For(row.key, iniDistance);
        const bool own = CurrentDistances().Has(row.key);
        // The slider shows the distance as it is; a number typed into the
        // ini between two stops is not rounded until the slider is moved.
        const std::string label = RunDistanceLabel(distance);
        int step = RunDistanceStep(distance);

        // By place in the list: two of the same follower (a console copy)
        // share a key.
        Im::PushID(static_cast<int>(i));
        Im::SetNextItemWidth(Im::GetFontSize() * 14.0f);
        // The label is the slider's whole text: no number of its own, and no
        // typing one in, which would be read as a count of stops.
        const bool moved =
            Im::SliderInt("##run", &step, 0, kRunDistanceSteps, label.c_str(),
                          Im::ImGuiSliderFlags_AlwaysClamp | Im::ImGuiSliderFlags_NoInput);
        if (moved && RunDistanceAtStep(step) != distance)
            CurrentDistances().Set(row.key, row.name, RunDistanceAtStep(step));
        if (Im::IsItemDeactivatedAfterEdit())
            log::info("menu: {} [{}] runs {} now", row.name, row.key,
                      RunDistanceLabel(CurrentDistances().For(row.key, iniDistance)));
        Im::SameLine(0.0f, -1.0f);
        Im::TextUnformatted(row.name.c_str());
        if (!own)
        {
            Im::SameLine(0.0f, -1.0f);
            Im::TextDisabled("%s", "(default)");
        }
        Im::PopID();
    }

    Im::Separator();
    Note(fmt::format("Default: {}.", RunDistanceLabel(iniDistance)));
}

// The help-up animation: on or off, the player's key for it, and whether what
// plays it was found (game/HelpUpPair.h).
void __stdcall RenderAnimations()
{
    const auto lock = LockState();
    if (!CurrentSettings().enabled)
    {
        ModOff();
        return;
    }
    Settings changed = CurrentSettings();
    if (Im::Checkbox("Help-up animations", &changed.animations))
    {
        const bool wrote = SaveBalance(changed);
        ApplyBalance();
        log::info("menu: the help-up animations: {}{}", changed.animations ? "on" : "off",
                  wrote ? "" : " (NOT written to FollowerHelpUp_Balance.ini)");
    }
    Note("Played when the ring is full. Off: they just stand up.");
    const PairsFound found = WhatPairsFound();
    if (changed.animations && found.injector && found.gameFits && !found.givenUp)
        KeyChoices();
    Im::Separator();

    if (!found.injector)
    {
        Im::TextUnformatted("Animation Injector: not found");
        Note("Needed only for the animations.");
        return;
    }
    Im::TextUnformatted(
        fmt::format("Animation Injector: {}", found.version.empty() ? "found" : found.version).c_str());
    if (found.tooOld)
        Note("Too old: 1.1.0 or later is needed.");
    if (!found.gameFits)
        Note("No animations on this version of the game.");
    if (found.filesMissing == 0)
        Im::TextUnformatted("Animation files: OK");
    else
    {
        Im::TextUnformatted(fmt::format("Animation files: {} of {} missing", found.filesMissing, found.files).c_str());
        Note("Reinstall Follower Help Up.");
    }
    if (found.givenUp)
        Note("The animations failed and are off until you restart the game. See AnimationInjector.log.");
}

// The defeat mods found in this load order, and what to set in each. Only
// those found: a list of every supported one would read as if they worked
// together.
void __stdcall RenderCompatibility()
{
    std::size_t found = 0;
    for (const DefeatMod &mod : SupportedDefeatMods())
    {
        if (!mod.loaded)
            continue;
        if (found++ != 0)
            Im::Separator();
        Im::Text("%s detected", mod.name);
        Note(mod.advice);
    }
    if (found == 0 && AnyDeathModPresent())
    {
        Im::TextWrapped("%s", "Your defeat mod is not supported.");
        Note("Followers help each other up, but not you.");
    }
    else if (found == 0)
    {
        Im::TextWrapped("%s", "No defeat mod installed.");
        Note("Followers can help you up too: switch on \"Fall instead of dying\" in Settings.");
    }
    else if (found > 1)
    {
        Im::Separator();
        Note("Use only one defeat mod at a time.");
    }
    // Said only in the log until rc3 (review of rc1).
    if (const std::string trouble = RunOrderSourceTrouble(); !trouble.empty())
    {
        Im::Separator();
        Note(trouble);
    }
}

// The numbers of a raise, as the ini's [Balance] has them: moved here, they
// are written to the menu's balance file, FollowerHelpUp_Balance.ini, and
// taken by the mod (game/Settings.h, SaveBalance).
// What is being dragged is kept apart until the slider is let go, so that a
// drag is one write.
Settings g_balanceEdit;
bool g_balanceDirty = false;

// A slider of whole percents. True once it is let go after a change.
bool PercentSlider(const char *label, const char *note, float &value, int least, int most,
                   const char *format = "%d%%")
{
    int whole = static_cast<int>(std::lround(value));
    Im::PushID(label);
    Im::SetNextItemWidth(Im::GetFontSize() * 14.0f);
    if (Im::SliderInt("##percent", &whole, least, most, format,
                      Im::ImGuiSliderFlags_AlwaysClamp | Im::ImGuiSliderFlags_NoInput) &&
        static_cast<float>(whole) != value)
    {
        value = static_cast<float>(whole);
        g_balanceDirty = true;
    }
    const bool done = Im::IsItemDeactivatedAfterEdit();
    Im::SameLine(0.0f, -1.0f);
    Im::TextUnformatted(label);
    Im::PopID();
    Note(note);
    return done;
}

// A slider of seconds, in halves or (`whole`) in whole seconds. True once it
// is let go after a change.
bool SecondsSlider(const char *label, const char *note, double &value, double least, double most, bool whole = false,
                   const char *unit = "s")
{
    const double per = whole ? 1.0 : 2.0;
    int stop = static_cast<int>(std::lround(value * per));
    const std::string shown = whole ? fmt::format("{} {}", stop, unit) : fmt::format("{:.1f} {}", stop / per, unit);
    Im::PushID(label);
    Im::SetNextItemWidth(Im::GetFontSize() * 14.0f);
    if (Im::SliderInt("##seconds", &stop, static_cast<int>(std::lround(least * per)),
                      static_cast<int>(std::lround(most * per)), shown.c_str(),
                      Im::ImGuiSliderFlags_AlwaysClamp | Im::ImGuiSliderFlags_NoInput) &&
        stop / per != value)
    {
        value = stop / per;
        g_balanceDirty = true;
    }
    const bool done = Im::IsItemDeactivatedAfterEdit();
    Im::SameLine(0.0f, -1.0f);
    Im::TextUnformatted(label);
    Im::PopID();
    Note(note);
    return done;
}

void __stdcall RenderBalance()
{
    const auto lock = LockState();
    if (!CurrentSettings().enabled)
    {
        ModOff();
        return;
    }
    // Nothing being dragged: what the mod runs on, which a load may have changed.
    if (!g_balanceDirty)
        g_balanceEdit = CurrentSettings();
    Settings &b = g_balanceEdit;

    Note("The same for every save. Mod updates keep them.");
    Im::Separator();

    bool done = false;
    done |= SecondsSlider("Time by the fallen", "How long the helper has to stay by them.",
                          b.holdSeconds, 0.5, 10.0);
    done |= PercentSlider("Health on standing", "Share of their maximum health.",
                          b.raiseHealthPercent, 5, 90);
    done |= PercentSlider("Stamina cost", "Share of the helper's maximum. With less, they help only you.",
                          b.staminaCostPercent, 0, 100);
    done |= PercentSlider("Cover while helping", "Share of the damage the helper gets back.",
                          b.coverPercent, 0, 100);
    done |= PercentSlider("Too hurt to help under", "Below this health a follower does not help.",
                          b.retreatHealthPercent, 0, 90);
    done |= SecondsSlider("Rest after a failed attempt", "Before the same follower tries again. None when you are down.",
                          b.restSeconds, 0.0, 30.0);
    if (Im::Checkbox("Once a fight", &b.oncePerFight))
    {
        g_balanceDirty = true;
        done = true;
    }
    Note("Each can be helped up once a fight. Off: every time they fall.");
    Im::Separator();
    // Only where the own fall can be had at all, as its switch on Settings.
    if (!AnyDefeatModLoaded() && !AnyDeathModPresent())
    {
        done |= SecondsSlider("Fallen: wait for a helper",
                              "\"Fall instead of dying\": how long before you die without help.",
                              b.fallWaitSeconds, 5.0, 60.0, /*whole*/ true);
        Im::Separator();
    }
    if (Im::Button("Reset to defaults"))
    {
        // The animations and their key are not balance, and not on this page.
        Settings defaults;
        defaults.animations = b.animations;
        defaults.helpKey = b.helpKey;
        defaults.helpButton = b.helpButton;
        CopyStages(defaults, b);
        CopyBalance(b, defaults);
        g_balanceDirty = true;
        done = true;
    }

    if (done && g_balanceDirty)
    {
        g_balanceDirty = false;
        const bool wrote = SaveBalance(b);
        ApplyBalance();
        log::info("menu: balance -- {:.1f} s by the fallen, {:.0f}% health, {:.0f}% stamina, cover {:.0f}%, too hurt "
                  "under {:.0f}%, rest {:.1f} s, {}, the fallen player waits {:.1f} s{}",
                  b.holdSeconds, b.raiseHealthPercent, b.staminaCostPercent, b.coverPercent, b.retreatHealthPercent,
                  b.restSeconds, b.oncePerFight ? "once a fight" : "as often as they fall", b.fallWaitSeconds,
                  wrote ? "" : " (NOT written to FollowerHelpUp_Balance.ini)");
    }
}

// Ultimo Aliento (core/Falls.h): every number of the two stages.
void __stdcall RenderFalls()
{
    RouseTick();
    const auto lock = LockState();
    if (!CurrentSettings().enabled)
    {
        ModOff();
        return;
    }
    if (OtherDeathTimer())
    {
        Im::TextWrapped("%s", "Death Timer está instalado: desactívalo para usar las dos fases.");
        return;
    }
    if (!g_balanceDirty)
        g_balanceEdit = CurrentSettings();
    Settings &b = g_balanceEdit;
    bool done = false;
    const auto box = [&done](const char *label, const char *note, bool &value) {
        if (Im::Checkbox(label, &value))
            done = g_balanceDirty = true;
        Note(note);
    };
    box("Dos fases de caída", "Apagado: funciona como el Follower Help Up original.", b.downStages);
    if (b.downStages)
    {
        Im::Separator();
        done |= SecondsSlider("Aro dorado", "Tiempo sin ayuda antes de quedar inconsciente.", b.goldSeconds, 5.0, 180.0, true);
        done |= SecondsSlider("Aro rojo", "Tiempo sin ayuda antes de morir. Se pausa mientras lo atienden.", b.redSeconds, 10.0, 300.0, true);
        done |= SecondsSlider("Levantar a un inconsciente", "El tiempo del aro dorado está en Balance.", b.redHoldSeconds, 0.5, 30.0);
        box("Los seguidores pueden morir", "Los esenciales (de misión) nunca mueren.", b.followersDie);
        box("Caer como un cuerpo", "Apagado: el inconsciente se queda de rodillas.", b.ragdoll);
        done |= PercentSlider("Tamaño de los aros", "", b.ringSizePercent, 50, 250);
        box("Levantar manteniendo la tecla", "Estilo Left 4 Dead: si sueltas, se pausa. Apagado: como el original.", b.holdToHelp);
        Im::Separator();
        Note("Cuando no ves al caído, su aro va a una esquina:");
        static const char *const kCorners[] = {"Arriba a la izquierda", "Arriba a la derecha", "Abajo a la izquierda",
                                               "Abajo a la derecha"};
        if (Im::Combo("Esquina", &b.dockCorner, kCorners, 4))
            done = g_balanceDirty = true;
        done |= PercentSlider("Distancia al borde lateral", "", b.dockXPercent, 0, 40);
        done |= PercentSlider("Distancia al borde superior o inferior", "", b.dockYPercent, 0, 60);
        done |= PercentSlider("Tamaño en la esquina", "", b.dockSizePercent, 40, 150);
        Im::Separator();
        const char *unit = b.woundIsPercent ? "%d%%" : "%d";
        done |= PercentSlider("Vida máxima que quita cada caída", "Se acumula.", b.woundHealth, 0, b.woundIsPercent ? 50 : 200, unit);
        box("En porcentaje", "Apagado: puntos de vida.", b.woundIsPercent);
        done |= PercentSlider("Límite de vida perdida", "Entre todas las heridas.", b.woundCapPercent, 0, 90);
        double hours = b.woundHours;
        done |= SecondsSlider("Duración de cada herida", "Horas del juego.", hours, 1.0, 168.0, true, "h");
        b.woundHours = hours;
        Im::Separator();
        Note("Probabilidad de caer inconsciente de golpe:");
        done |= PercentSlider("Con 1 herida", "", b.faintPercent1, 0, 100);
        done |= PercentSlider("Con 2 heridas", "", b.faintPercent2, 0, 100);
        done |= PercentSlider("Con 3 o más", "", b.faintPercent3, 0, 100);
        Im::Separator();
        const double hoursNow = GameHours();
        for (const RosterRow &row : Roster())
            if (const int wounds = CurrentWounds().Count(row.key); wounds > 0)
                Im::TextUnformatted(fmt::format("{}: {} herida(s), la próxima sana en {:.0f} h", row.name, wounds,
                                                std::ceil(CurrentWounds().NextHeals(row.key, hoursNow)))
                                        .c_str());
            else
                Im::TextUnformatted(fmt::format("{}: sin heridas", row.name).c_str());
    }
    if (done && g_balanceDirty)
    {
        g_balanceDirty = false;
        const bool wrote = SaveBalance(b);
        ApplyBalance();
        log::info("menu: the stages changed{}", wrote ? "" : " (NOT written to FollowerHelpUp_Balance.ini)");
    }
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
    SKSEMenuFramework::AddSectionItem("Balance", RenderBalance);
    SKSEMenuFramework::AddSectionItem("Animations", RenderAnimations);
    SKSEMenuFramework::AddSectionItem("Compatibility", RenderCompatibility);
    log::info("menu: pages \"Follower Help Up / Settings\", \"Balance\", \"Animations\" and \"Compatibility\" "
              "registered with SKSE Menu Framework");
}

} // namespace fhu::game
