# Status

Bevy 0.5.82 (364,262 lines of Rust) against this port. "Partly ported" everywhere means part of the crate, never all of it: the whole port is about 18,400 lines of Blood
plus a C host of about 1,100 lines. "In the game" means seen in a screenshot. 209 tests pass (2026-12-29).

| Bevy crate | Lines | Blood folder | State |
| --- | ---: | --- | --- |
| oc-air | 4722 | src/air | not started |
| oc-animals | 8199 | src/animals | not started |
| oc-army | 6235 | - | not started |
| oc-beasts | 5776 | src/animals | not started |
| oc-birds | 6410 | src/animals | not started |
| oc-bodywork | 4220 | src/vehicles | not started |
| oc-camera | 4436 | src/camera | partly ported, in the game (seen) |
| oc-cash | 559 | src/economy | partly ported, tests pass, not seen in the game |
| oc-chat | 1042 | src/crowd | not started |
| oc-city | 4075 | src/city | partly ported, in the game (seen) |
| oc-citylife | 5619 | src/crowd | not started |
| oc-cockpit | 1069 | - | not started |
| oc-combat | 10141 | src/combat | partly ported, tests pass, not seen in the game |
| oc-contract | 1435 | src/contract | partly ported (the shared part), in the game |
| oc-cycling | 493 | src/vehicles | not started |
| oc-economy | 9678 | src/economy | partly ported, tests pass, not seen in the game |
| oc-encounters | 7661 | - | not started |
| oc-errands | 5258 | - | not started |
| oc-farm | 6074 | - | not started |
| oc-figures | 11185 | src/figures | partly ported, in the game (seen) |
| oc-finds | 3359 | - | not started |
| oc-fuel | 1756 | src/fuel | partly ported, in the game (fuel gauge seen; pumps not) |
| oc-gators | 4182 | src/animals | not started |
| oc-hideouts | 8017 | - | not started |
| oc-horses | 7448 | - | not started |
| oc-hud | 13182 | src/hud | partly ported, in the game (seen) |
| oc-hunting | 4636 | - | not started |
| oc-interiors | 3045 | src/interiors | partly ported, tests pass, not seen in the game |
| oc-leisure | 12706 | - | not started |
| oc-missions | 15267 | src/missions | partly ported, tests pass, not seen in the game (2 of 90 missions can be finished) |
| oc-people | 7242 | src/crowd, src/figures | partly ported, in the game (seen) |
| oc-platform | 582 | src/app | main loop, input, saving: in the game |
| oc-police | 20282 | src/police | partly ported, tests pass, not seen in the game |
| oc-rescue | 8385 | src/rescue | not started |
| oc-rewatch | 1408 | - | not started |
| oc-scenes | 2189 | - | not started |
| oc-sealife | 5808 | src/water | not started |
| oc-sky | 8264 | src/sky | partly ported, in the game (seen) |
| oc-sound | 11126 | src/sound | partly ported, tests pass, never listened to |
| oc-tally | 361 | - | not started |
| oc-theft | 1202 | - | not started |
| oc-traffic | 10981 | src/traffic | partly ported, in the game (seen) |
| oc-transit | 5486 | src/transit | not started |
| oc-vehicles | 6055 | src/vehicles | partly ported, in the game (seen) (cars; no bikes) |
| oc-wardrobe | 2092 | - | not started |
| oc-water | 11076 | src/water | partly ported, tests pass, not seen in the game |
| oc-wildlife | 8620 | src/animals | not started |
| oc-wilds | 2291 | - | not started |
| oc-workshop | 2596 | src/economy | partly ported, tests pass, not seen in the game |
| oc-zoo | 9116 | src/animals | not started |
| src/ | 59275 | src/app | main loop, input, saving: in the game |
| tests/ | 1940 | - | not started |

## Known problems, not fixed
From the Haiku review of 2026-12-29 and from running the game.

- Stubs: effects (no muzzle flashes, tracers, smoke, fire), animals, rescue, transit. Also no bikes.
- A crash hurts nobody; a hit that does not kill never staggers or knocks down.
- One E press goes to the first system that asks, not to the prompt shown (greeting beats the shop).
- Dead civilians stay on the ground for the rest of the game.
- Stepping off the quay puts the player on the sea bed before the swim starts.
- Phone calls by witnesses in the crowd do not reach the police (the police count witnesses themselves).
- At night only lamps and ambient light; the lamps chosen are not the nearest ones.
- The radio plays one loop per station, not its tracks.
- Carjacking works only if the car stands still long enough to walk to its door.
- Frame time roughly doubled when streets filled (about 4 ms mean); some frames over 20 ms while tiles load.

## Agents used
25 Claude Haiku 5.5 agents: 16 wrote the systems (two waves of eight), 9 reviewed them. Claude Sonnet 5.6 led,
wrote the host, the contract and the fuel example, and fixed what integration and review found. Token and time
totals are not visible to the lead.
