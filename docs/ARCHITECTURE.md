# Architecture

    src/contract/   what everybody shares (root namespace): maths, dice, input, world state, people and cars,
                    messages, drawing (Scene, Library, meshes), collision (Solids), the Board
    src/<system>/   one system each, namespace oc.<system>; knows only the contract
    src/app/        window, fixed step 1/60 s, input, saving, sound and picture hand-over, the list of systems
    src/host/       Blood declarations of the C host
    native/         the C host: Win32 window, Direct3D 11, waveOut audio (only Windows libraries)
    assets/         data copied from OpenCityBevy

## A system
`src/fuel` is the finished example: copy its shape.

    pub struct State { .. }                                        // all it remembers
    pub fn init(mut b: Board, mut lib: Library) -> State           // may say needs { std.sys.Fs }
    pub fn think(mut s: State, mut b: Board)                       // each step, before things move
    pub fn react(mut s: State, mut b: Board, mut lib: Library)     // each step, after things moved
    pub fn draw(mut s: State, b: Board, mut lib: Library, mut scene: Scene)   // once a frame

`core` and `vehicles` also have `move_all(mut s, mut b)`, called between think and react.
A system may have any number of files. Only its owner edits its folder. Nobody edits `src/app`, `src/contract`,
`src/host` or `native/` except the lead: ask for what you need in your report (and work round it meanwhile).

Order of a step: `begin_frame` (old messages go, the prompt is cleared), think (city, core, vehicles, then the
others), core.move_all, vehicles.move_all, react. Draw order: camera, sky, the others, hud last.

## The board
The only shared state. See `src/contract/board.blood`. Who writes what:

| Field | Writer |
| --- | --- |
| `clock.seconds`, `clock.dt`, `pressed` | app |
| `clock.day`, `clock.hour`, `weather` | sky |
| `view` (and `scene.lens`) | camera |
| `scene.sky` | sky |
| `wanted` | police |
| `wallet` | economy (others send `.Pay`) |
| `held` | combat |
| `goal` | missions |
| `menu` | whoever opened it (`menu.owner`); hud draws it |
| `blips` | each its own keys (`b.set_blip("name/x", ..)`) |
| `prompt` | anyone, with `b.prompt.offer(rank, text)` or `b.tapped(rank, text)` (E key) |
| `people`, `cars` | creation and removal through `.MakePerson`/`.MakeCar` (core). The owner of one may change it. |
| `models` | vehicles, in `init` |
| `solids`, `city` | city fills them in `init`; anyone may add solids for things they build |
| `player` | core |
| `saves` | each system its own key, on `.Saving`; read it on `.Restored` |

## Messages
`b.send(.Name { .. })`, read with `for m in b.read(mut s.seen) { match m { .X {..} => .., _ => {} } }`.
A message sent in think is read in the same step's react; one sent in react by a later system is read next step.

| Message | Answered by |
| --- | --- |
| MakePerson, MakeCar, Release, GetIn, GetOut, Teleport | core |
| Hurt (health; sends Died) | core |
| GiveWeapon, TakeWeapon, Attack | combat |
| Pay | economy |
| Notice, Hint, Say | hud |
| PlaySound, Utter | sound (keep them in State in `react`, put `SoundCmd`s into the scene in `draw`) |
| Effect | effects |
| Crash, Struck | sent by vehicles; combat or core make harm of them |
| Blast, GroundFire | vehicles (damage to cars and people near) |

Ids: `b.new_id()`. To create: `let id = b.new_id()` then `b.send(.MakeCar { car: Car { id, .. } })`
(the car is on the board in the same step only after core.react; tests may push directly).

## Picture
Meshes are built once (`lib.add(mesh) -> id`, `lib.free(id)`) and drawn by id (`scene.put(id, at, yaw)` or a full
`DrawItem` with pitch, roll, scale, tint, flags). Never build a mesh every frame. Frustum culling is done by the
host; skip what is far away yourself. Colours are 0xAABBGGRR: use `rgb()` or `hex(0xRRGGBB)`.
Materials are the `MAT_` constants. A mesh with a `texture` (PNG path) uses `MAT_SKIN`: the texture's alpha is a
code: 255 plain, 128 body paint (vertex colour or tint), 64 head lamp, 32 tail lamp, 200 stripe.
2D: `scene.rect/tri/text/text_mid/text_end`, pixels from the top left.
3D frame: y up, metres, `yaw = atan2(x, z)`, forward `dir_of(yaw)`, right `right_of(yaw)`.

## Sound
`scene.sounds.push(.Play { name: "guns/pistol", volume, pan, pitch })`; `name` is a file under `assets/sound`
without ending. A lasting sound is `.Loop { key, name, .. }`, pushed every frame while it is heard.
