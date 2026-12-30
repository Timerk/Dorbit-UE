# Visual direction

Phase 2 finishes the look of the Unreal port. Every place, ship and effect
should hold up beside the [bay departure](README.md) at Outpost 01. Read the
[acceptance record](ACCEPTANCE.md) for evidence and the
[visual development skill](../.agents/skills/aaa-visual-development/SKILL.md)
for the review process.

## What the player should feel

Working machinery in a damaged, inhabited frontier. Large dark shapes carry
the frame, warm practical lights mark where people work, and saturated
colour belongs to things that act: drives, weapons, shields and markers.
The ship, the target and incoming fire always win over scenery.

## Every sector is one place

The sky, planet, rocks, dust and structures share one light and one mineral.
A cropped view without the sky should still identify the sector.

| Place | Rock and dust | Structure | Light |
| --- | --- | --- | --- |
| M1 Outpost 01 | Blue-grey basalt | White and cobalt docks, war debris | Cool sun, amber work lights |
| M2 Outer Patrol | Ochre regolith | Refinery towers rooted in rock | Low gold sun |
| M3 Debris Fields | Rust-stained iron | Torn hulls with exposed ribs and dead bays | Red-brown, sparse failing lamps |
| M4 Frontier | Pale ash and ice | Resonator pipes with mounted survey lamps | Cold white sun, cyan bands, violet-indigo gas |
| M5 Last Light | Green-black weathered stone | Orchard: berths, suspended drums, serviced spine | Dim teal, warm grow lights |
| Vashar Rift | Violet crystal shards | Broken ring segments leaning to the black hole | Magenta rim |
| Korrath Bastion | Scorched slag | Heavy fortress ribs and vents | Ember underlight |
| Sylith Hollow | Jade growth over stone | Curved organic arches | Soft green rim |

No plain slab ends, floating lamps or repeated box vents within the nearest
normal flying distance. Show how loads are carried. Leave some quiet panels.

## Ships and contacts

Keep every approved hull silhouette. Undersides stay readable in shade with
reflected sector light, never as black cutouts or evenly lit plastic. The
Harbinger and Shield Drone need their own outline without relying on red.
Small contacts show a drive or core light at targetable range.

## Combat

Each event has a beginning, a peak and an aftermath at 1x speed.

- Destruction scales with the hull. A fighter pops, a heavy breaks up, and a
  boss gives a staged death at least 1.5 times its hull across, with
  secondary blasts, cooling fragments and smoke that lingers about three
  seconds. Loot timing never changes.
- Shields are thin at the centre and bright at the hit. A barrier must leave
  the boss and its drones visible through it.
- A badly hurt hull trails smoke and sparks.
- Reduced motion and effects settings keep their meaning.

## Flight HUD

Match the approved [Godot combat design](https://github.com/Timerk/Dorbit/blob/5b57e1d5/docs/hud-design/flight-hud-combat.webp).
The middle of the screen belongs to the fight. Give each fact one place.
Show an instruction only when the pilot can act on it now. Selected target
details sit beside its bracket or in the target card, never both. Text over
scenery needs a quiet backing and must hold up over white planets.
Preserve every key, control position preference, accessible scale and
warning.

## Limits

- 60 FPS at 1920 x 1080 on the RX 590 profile. p99 no worse than the last
  recorded pair run by more than 0.5 ms.
- Collision, movement, timing, rules, saves and network layout stay as they are.
- No new committed Unreal packages. Materials, meshes and textures come from
  `Tools/import_trial.py`, the kit and runtime placement.
- A still can fail a view. Only motion can pass it.
