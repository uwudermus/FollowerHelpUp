#pragma once
// The help-up animation: helper and fallen together, played by Animation
// Injector (optional; its own mod, ours only sends it an event). Three sides
// of the fallen have clips (core/HelpSide.h). The helper is put on the
// nearest side that fits, in a quarter of a second, and the pair starts; the
// fallen is never moved or turned. Tried out in a plugin of its own first
// (branch anim-probe, probes 10 to 19, December 2026). Game thread only.

#include "core/FallenHold.h"

#include <functional>
#include <string>

namespace fhu::game
{

// Once, after the game's data is loaded: whether Animation Injector is there.
void InstallPairs();
// Whether animations are asked for at all: it is there, the menu's switch is
// on, and it has not refused every one so far (core/PairRefusals.h).
[[nodiscard]] bool PairsOn();
// The menu's switch. Taken with the balance, once no help up is under way.
void SetPairsWanted(bool wanted);

// What the menu's Status page says of it: looked for once, as the game
// starts, the two last as they are now. With the state lock held.
struct PairsFound
{
    bool injector = false;     // AnimationInjector.dll is loaded
    std::string version;       // its own, "1.1.7"; empty if it did not say
    bool tooOld = false;       // older than the first that reads our file
    bool gameFits = false;     // not on VR
    int files = 0;             // ours: the pairs and their clips
    int filesMissing = 0;
    std::string firstMissing;
    bool givenUp = false;      // refused every time so far: none asked for any more
};
[[nodiscard]] PairsFound WhatPairsFound();

// Why no animation can play for these two, whatever the place; null: one may.
// It is there, the fall is one it suits (core/FallenHold.h), and -- `cameraToo`
// -- nobody is in first person who would be in it.
[[nodiscard]] const char *WhyNoPair(RE::Actor *fallen, RE::Actor *helper, bool cameraToo = true);
[[nodiscard]] inline bool PairMayPlay(RE::Actor *fallen, RE::Actor *helper, bool cameraToo = true)
{
    return WhyNoPair(fallen, helper, cameraToo) == nullptr;
}
[[nodiscard]] bool InFirstPerson();

// Why the player cannot be the helper of one just now, whatever the place: on
// a mount, swimming, or in a paired animation already. Null: they can.
[[nodiscard]] const char *PlayerTakenUp(RE::Actor *player);

// Whether the player stands within a metre of one of the fallen's sides, and
// there is one the animation can be played from; none with somebody else in the
// way at the side nearest to them. By a side and none will do: `why` says what
// was wrong with each.
[[nodiscard]] bool PlayerBySide(RE::Actor *fallen, RE::Actor *player, std::string &why);

// Keeps someone from turning: the sides are round their face. Not the player.
void HoldHeading(RE::Actor *fallen, float heading);

// One pair, from the search for a side to the end of the clip.
struct PairRun
{
    enum class Stage
    {
        Seek,    // a side that fits is looked for, or waited for
        Glide,   // the helper is being put on it
        Asked,   // a defeat mod has the fallen: asked to stand them up, its answer waited for
        Sent,    // Animation Injector was asked
        Playing, // it plays
    };
    Stage stage = Stage::Seek;
    RE::ActorHandle fallen;
    RE::ActorHandle helper;
    Hold hold = Hold::None;  // who has the fallen down
    float reach = 0.0f;      // how far from the fallen the helper may be taken from
    float clock = 0.0f;
    float stageAt = 0.0f;
    float nextTry = 0.0f;
    int tries = 0;           // events sent
    bool raised = false;     // the fallen's health is back (the caller's doing)
    float heading = 0.0f;    // the fallen's, held until the pair has them
    const char *event = nullptr; // what began it
    bool letGo = false;      // the exit was sent by us
    int side = 0;
    bool there = false;      // on the mark since the last frame
    RE::NiPoint3 from;
    float fromHeading = 0.0f;
    float markZ = 0.0f;
    bool round = false;      // gone to round the fallen, not straight
    float apart = 0.0f;      // from the fallen at the least, when put there
};

enum class PairStep
{
    Going,
    NoPlay, // nothing will play: the caller raises them without it, if they are not up yet
    Lost,   // the helper cannot go on just now, or the fallen is up: the help goes on as before
    Over,   // it played to its end
};

[[nodiscard]] PairRun BeginPair(RE::Actor *fallen, RE::Actor *helper, float reach);

// One frame of it.
// `raise` is called once, at the moment the fallen's health is to come back:
// as the pair has them, or before the event where it would refuse one lying
// down. One held by a defeat mod is raised with the helper on the mark, and the
// event goes as the mod has them up (game/FallenHold.h). The mod's own clock
// runs meanwhile, so a side is looked for once: none, and they are raised at
// once without it.
[[nodiscard]] PairStep StepPair(PairRun &run, float seconds, bool helperDown, bool helperKnocked,
                                const std::function<void()> &raise);

// Given up from outside (a load, the attempt's end): the mark on the fallen
// is taken off. Safe to call twice.
void DropPair(PairRun &run);

} // namespace fhu::game
