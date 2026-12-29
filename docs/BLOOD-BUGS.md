# Blood: bugs and rough edges found

Version 0.0.25 on Windows. "Rough edge" means it is perhaps intended but cost time.

| # | What | Small example | Kind |
| --- | --- | --- | --- |
| 1 | A test title equal to a function name is `duplicate_definition` | `fn two() -> u8 { 2 }` and `test "two" { assert two() == 2 }` | rough edge |
| 2 | One syntax error in any file refuses all tests of the whole workspace, also of packages that do not use it | two packages, break one, `blood test` the other | rough edge |
| 3 | No `std.math.sin`; it is a method, `x.sin()` | `std.math.sin(1.0)` is unbound | documentation |
| 4 | `blood test` type-checks only what tests reach, so a broken function passes until `blood check` | a `pub fn` with a type error that no test calls | rough edge |
| 5 | A stored or returned read parameter is refused (`moved_read_param`) and needs `move` or `.clone()` | `fn f(s: str) -> Named { Named { name: s } }` | rough edge |
| 6 | A `mut` parameter needs `mut` at every call site, also for an indexed element, and refuses a temporary | `fn g(mut x: u32)` called as `g(x)` or `g(make())` | rough edge |
| 7 | `try` over calls with different failure types is refused | two calls failing `A` and `B` in one `try` block | rough edge |
| 8 | A decoder test passed while the loader read nested arrays as zeros: `as_f64` on an array is just `.None` | `v.at_view(0)` of `[[1,2]]` then `as_f64()` | not a bug, a trap |
