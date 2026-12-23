# Follower Help Up + Último Aliento

> **Versión modificada** (diciembre de 2026) de [Follower Help Up](https://github.com/donisiomado677/FollowerHelpUp)
> 0.6.0, de Heppylolk66tyy, bajo la misma licencia GPL-3.0. Reemplaza al original: no instales los dos.
>
> Cambios: dos fases de caída (aro dorado y aro rojo de muerte), heridas acumulables que quitan vida máxima,
> probabilidad de caer inconsciente, aros de fuego y una página nueva en el menú. Lo nuevo está en
> `src/core/Falls.*`, `src/core/RingLook.h` y `src/game/Falls.*`.


An SKSE plugin for Skyrim Special Edition. When a follower goes down in a fight, another one runs
over, takes their hand and pulls them back to their feet. They'll do the same for you, and you can
help them up too.

No ESP, no scripts. Works with any follower framework. Safe to add or remove mid-playthrough.

- **Download:** [Nexus Mods](https://www.nexusmods.com/skyrimspecialedition/mods/202862)
- **Mod authors:** how to hook into it, what it changes in the game, and how to build it are in
  [MODDING.md](MODDING.md)

## Requirements

- Skyrim SE/AE **1.5.97**, **1.6.1170** or **1.7.104**, and the matching [SKSE64](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352)
- Optional, for the animations: [Animation Injector](https://www.nexusmods.com/skyrimspecialedition/mods/197945)
  (tested with 1.1.7 and 1.2.0). No Nemesis or Pandora run needed.

One download for all three versions. Other versions aren't tested, and VR isn't supported.

## How it plays

- **Followers look out for each other.** When one goes down, the nearest follower who can help breaks
  off, runs over and pulls them up. A ring over the downed follower shows how long it takes.
- **They come for you too.** With *Fall instead of dying* (on by default), a killing blow in combat
  knocks you down instead of killing you, and your followers rush over to get you back up. If no one
  reaches you in time, you die for real. You can't save while you're down.
- **Look around while you're down.** Turn the camera with the mouse or right stick and zoom with the
  mouse wheel.
- **You can return the favor.** Stand next to a downed follower until the ring fills, then press the key
  that appears over them. If it's greyed out, move around them a little. If a follower is still on
  the way, they leave it to you.
- **Nobody gets up on their own.** A downed follower stays down until someone helps or heals them, or the
  fight is over. On Easy they get back up by themselves after a while, as in the base game.
- **Animations.** Seven of them, from the front and from either side, for followers and for
  you. Neither of you can be hurt while one plays.
- **Getting back up has a price.** You come back on low health, the helper spends stamina, and
  everyone can only be helped up so many times per fight: three on Normal, once on Hard, no limit on
  Easy. All of it can be tuned in the menu.

## Defeat mods

Follower Help Up works on its own. If you already use a defeat mod, it works with these:

| Mod | What to set in it |
|---|---|
| Death Alternative - Your Money or Your Life | nothing |
| Acheron / Acheron NG | turn off *Defeat Followers alongside Player*, set *Mid Combat Event Chance* to 0% |
| Shadow of Skyrim | set *Bleedout Style* to Animation and *Bleedout Timer* to 20 s or more, leave *Allow Revive* on. You get back up without the animation with this one |
| [Revenge and Respawn](https://www.nexusmods.com/skyrimspecialedition/mods/193087) 1.4 or later | nothing. If no one can help you up, it takes over instead of you dying |

These were tested on 1.6.1170 only.

With Death Alternative, Acheron or Shadow of Skyrim, *Fall instead of dying* is turned off for you.
Using another defeat mod? Turn off *Fall instead of dying* in the menu. Followers will still help each
other up, just not you, unless its author has hooked it into Follower Help Up ([MODDING.md](MODDING.md)).

## Settings

Everything is under **Follower Help Up** in the SKSE Menu Framework window:

| Page | What's there |
|---|---|
| Settings | the difficulty, *Fall instead of dying*, *Helping hand* and its key, how far each follower will run to help, the animations and the glow |
| Status | whether the animations can play, the defeat mods you have, and what to set in them |

Pick **Easy**, **Normal** or **Hard**, or open *Fine-tune the numbers* and set each one yourself: health,
stamina, timings, help-ups per fight.

Updating the mod keeps your settings.

## Good to know

- Followers who weren't in the fight won't come running.
- In a big crowd, a follower can get held up for a few seconds.
- No room for the animation (steep ground, a wall, someone in the way)? They just stand up instead.
- The animations are third person only, and not for creature followers.
- Works with Fight With Me: its combat styles are left alone.
- Death Alternative and Precision: if you shake while you're down, turn off *Apply Hit Impulse* in
  Precision.

## What's new in 0.6.0

- **Now works on Skyrim 1.5.97 and 1.7.104** as well as 1.6.1170.
- **Easy, Normal and Hard**, in a redesigned menu. You can still set every number yourself.
- **Three help-ups per fight on Normal**, instead of one. Hard gives you one, Easy has no limit.
- **Downed followers stay down** until someone helps or heals them, or the fight ends. On Easy, or with
  the setting off, they get up on their own after a while.
- **You go first.** Stand next to a downed follower for a second and a follower still running to them
  leaves it to you.
- When the ring is full, the key to press takes its place.
- **Hands are free during the animation.** Drawn weapons and shields are hidden while it plays, then come back.
- The gold glow is now off by default, in older saves too. You can turn it back on in the menu.
- Fixed: followers sometimes got up by themselves while a helper was still running to them.

Older versions: [releases](https://github.com/donisiomado677/FollowerHelpUp/releases).

## Found a bug?

Open an [issue](https://github.com/donisiomado677/FollowerHelpUp/issues) or post on Nexus, and attach
`Documents\My Games\Skyrim Special Edition\SKSE\FollowerHelpUp.log`.

## Credits

- [Animation Injector](https://www.nexusmods.com/skyrimspecialedition/mods/197945) by lSmoothl plays
  the animations. They were made with Animation Tool - HKX Edit, also by lSmoothl.
- JykeJ, author of [Revenge and Respawn](https://www.nexusmods.com/skyrimspecialedition/mods/193087),
  built the integration with it.
- [Follower Tactics](https://github.com/Whocares66-Dev/SkyrimFollowerTactics): the idea was first tried
  in a fork of it.
- [Fight With Me](https://github.com/fatalCMD/fight-with-me) was the first to walk a follower through a
  fight with a combat area.
- [CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG), [SKSE](https://skse.silverlock.org/)
  and SKSE Menu Framework.

None of the other mods' code is in this one. The code, the animations and these texts were made with the
help of AI (Claude). License: GPL-3.0 (`LICENSE`); the notices for the libraries built into the DLL are in
`THIRD-PARTY-NOTICES.txt`.
