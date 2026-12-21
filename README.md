# Follower Help Up + Último Aliento

> **Versión modificada** (diciembre de 2026) de [Follower Help Up](https://github.com/donisiomado677/FollowerHelpUp)
> 0.4.1, de Heppylolk66tyy, bajo la misma licencia GPL-3.0. Reemplaza al original: no instales los dos.
>
> Cambios: dos fases de caída (aro dorado y aro rojo de muerte), heridas acumulables que quitan vida máxima,
> probabilidad de caer inconsciente, aros de fuego y una página nueva en el menú. Lo nuevo está en
> `src/core/Falls.*`, `src/core/RingLook.h` y `src/game/Falls.*`.


An SKSE plugin for Skyrim Special Edition. When a follower goes down in a fight, another follower
runs over, takes them by the hand and pulls them back up. Followers help you up too, and you can
help them.

No ESP, no scripts. Works with any follower framework. Safe to add or remove mid-playthrough.

- **Download:** [Nexus Mods](https://www.nexusmods.com/skyrimspecialedition/mods/202862)
- **Mod authors:** compatibility, how it works and building are in [MODDING.md](MODDING.md)

## What you need

- Skyrim SE **1.6.1170** and [SKSE64](https://skse.silverlock.org/)
- [Address Library for SKSE Plugins](https://www.nexusmods.com/skyrimspecialedition/mods/32444)
- [SKSE Menu Framework](https://www.nexusmods.com/skyrimspecialedition/mods/120352): the settings
  and the ring over the fallen
- Optional: [Animation Injector](https://www.nexusmods.com/skyrimspecialedition/mods/197945) for the
  help-up animations (tested with 1.1.7 and 1.2.0). No Nemesis or Pandora run

On 1.5.97 and VR a follower only helps someone they already stand next to.

## How it works

1. A follower goes down. The nearest one who can help runs over.
2. They stay by the fallen for 3 seconds while a ring fills.
3. The ring is full: they pull the fallen up.

It has a cost: the one raised stands with 30% health, the helper pays 30% stamina, and everyone can
be raised once per fight. On the way and by the fallen, the helper gets back half of the damage
taken. A follower under 25% health does not help. All of this can be changed in the menu.

**You help a follower.** Stand by them until the ring is full, then press the key in it (X, or A on
a gamepad). If the key is dim, try another side. Not pressed for 10 seconds, they stand up anyway, as
they do with the animations off.

**Followers help you.** This needs one of the two:

- **A defeat mod that puts you down.**

  | Mod | Set in it |
  |---|---|
  | Death Alternative - Your Money or Your Life | nothing |
  | Acheron, Acheron NG | *Defeat Followers alongside Player* off, *Mid Combat Event Chance* 0% |
  | Shadow of Skyrim | *Bleedout Style*: Animation, *Bleedout Timer*: 20 s or more |

  With any other defeat mod followers help each other, but not you.

- **The mod's own *Fall instead of dying*.** Off by default, and only there without a defeat mod. A
  killing blow in a fight puts you down. You get up when a follower helps or heals you, or when the
  fight is won. If nobody comes within 20 seconds, you die. You cannot save while you are down.

## Settings

Open SKSE Menu Framework, **Follower Help Up**:

| Page | What is there |
|---|---|
| Settings | who helps whom, the glow, how far each follower runs |
| Balance | health, stamina, times and the other numbers |
| Animations | on or off, and the key |
| Compatibility | the defeat mod found and what to set in it |

An update keeps your settings.

## Good to know

- The animations are third person only, and not for creatures. If there is no room (a wall, a steep
  slope, someone in the way), the fallen simply stands up.
- If a defeat mod puts you down, you are raised without the animation.
- In a thick crowd a follower may be held up for a few seconds before they get through.
- A follower who was not in the fight does not come.
- Works with Fight With Me: its combat styles are left alone.

## New in 0.4.1

- Followers run to the fallen instead of fighting their way over, and get there much more often.
- Enemies no longer put their weapons away next to you while you are down.
- A follower just raised gets to their feet before helping the next one.
- The green and red glow is gone, the gold one stays.

## Something is wrong?

Open an [issue](https://github.com/donisiomado677/FollowerHelpUp/issues) or write on Nexus, and attach
`Documents\My Games\Skyrim Special Edition\SKSE\FollowerHelpUp.log`.

## Credits

- [Animation Injector](https://www.nexusmods.com/skyrimspecialedition/mods/197945) by lSmoothl plays
  the animations. I made them with Animation Tool - HKX Edit, also by lSmoothl.
- [Follower Tactics](https://github.com/Whocares66-Dev/SkyrimFollowerTactics): the idea was first
  tried in a fork of it.
- [Fight With Me](https://github.com/fatalCMD/fight-with-me) was first to walk a follower through a
  fight with a combat area.
- [CommonLibSSE-NG](https://github.com/alandtse/CommonLibSSE-NG), [SKSE](https://skse.silverlock.org/)
  and SKSE Menu Framework.

None of the other mods' code is in this one. Licence: GPL-3.0 (`LICENSE`); the notices of the libraries
inside the DLL are in `THIRD-PARTY-NOTICES.txt`.
