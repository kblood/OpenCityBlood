# Writing Blood in this repository

Read first: `C:/Users/Caldor/AppData/Local/Programs/Blood/share/blood/skill/SKILL.md` and `references/traps.md`
(and `language.md` when unsure). `blood guide std` lists the standard library. This file is what we learned here.

## Things that cost time
- Root namespace: a file without a `namespace` line (all of `src/contract`) is visible everywhere by bare name.
  A system is `namespace oc.<name>`. A system never imports another system.
- There is no `std.math.sin`. Write `x.sin()`, `.cos()`, `.atan2(y)`, `.sqrt()`, `.floor()`, `.round()`, `.abs()`, `.min(y)`, `.max(y)`, `.exp()`.
- Conversions: `.to_f32() .to_f64() .to_i32() .to_u32() .to_u64() .to_i64() .to_u8()`. No implicit conversion.
- Integer overflow traps (also unsigned going below 0). Use `wrapping_add` / `wrapping_mul` for hashes.
- A literal list in `for` needs a suffix: `for i in [0u32, 1, 2]`, `for x in [1.5f32, 2.0]`.
- Strings: `"text $name and ${x}"` interpolates plain names. `$$` is a literal `$`, so a price is `"$$$cost"`.
  Only names go after `$`; put expressions into a `let` first.
- `str` is owned: `x.clone()` when you keep a copy. A `str` passes where `[u8]` is wanted.
- Parameters are read borrows. To change one: `mut x: T` in the signature AND `f(mut thing)` at the call.
- `for x in list` gives copies/views; to change elements index them: `for i in 0..v.len() { v[i].a = 1 }`.
- Structs marked `@derive(Copy)` (Person, Car, Vec3 ...) are copied: `let c: Car = b.cars[i]` is a copy,
  so write the change back with `b.cars[i].field = ...`.
- Maps: `Map.new()`, `m.insert(k, v)`, `m.lookup(k) -> Option<V>`, `m.contains(k)`, `m.remove(k)`.
- Option: `if x is .Some(v) { }`, `let .Some(v) = x else { return }`, `x ?? fallback`.
- Errors: functions that can fail say `fails { E }`; `try { a()? } catch { _ => .. }`.
- Files need `needs { std.sys.Fs }`: `std.sys.Fs.read_text(path)? / .read(path)? (bytes) / .list(dir)? / .exists(path)?`.
  Errors: `std.sys.IoError`, and `read_text` also `Malformed`.
- JSON: `@derive(std.Json) struct X { a: f32, b: str = "" }` then `std.json.decode<X>(text)?`. Unknown fields are ignored,
  missing fields take the default. Untyped: `std.json.decode<std.json.Value>(text)?` with `v.get_view(k)`,
  `at_view(i)`, `as_str()`, `as_f64()`, `len()`. There is no `std.json.parse`.
- f64 from 8 little-endian bytes: build the `u64`, then `std.f64.from_bits(u)`.
- Test titles are sentences. A title equal to a function's name is a `duplicate_definition`.
- One syntax error in ANY file under `src/` stops every build. That is why you test with `tools/test.sh`
  (contract + your folders only) and why you never leave a file half written.

- There is no `let mut`: write `let`; locals are mutable.
- Integers have no `.min`/`.max` methods: use `if`. A `str` out of a `view`: `.to_owned()`.
- A function called from another file of your folder must be `pub`. A parameter that is stored needs `move`.
- `blood test` type-checks only what the tests reach; `blood check` checks all (test.sh runs both).
- Test files that call a `needs { std.sys.Fs }` function need `provide { std.sys.Host } { .. }`.

## Commands (Git Bash)
    tools/test.sh fuel            # contract + src/fuel, in a private copy; waits for a free slot (max 4 at once)
    tools/build.sh                # the whole game -> opencity.exe
    tools/shot.sh shots/x.png 120 # run hidden and silent 120 frames, save a picture
Tests that read data: `std.sys.Env.var("OC_ROOT")` is the repository folder (test.sh sets it); tests may
`provide { std.sys.Host } { .. }`.

Never run a command that waits for input. The compiler is slow on a busy PC: give builds 5 to 10 minutes.
