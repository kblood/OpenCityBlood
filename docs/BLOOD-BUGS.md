# Blood: bugs and rough edges found

Version 0.0.25 on Windows. "Rough edge" means it is perhaps intended but cost time.

| # | What | Small example | Kind |
| --- | --- | --- | --- |
| 1 | A test title equal to a function name is `duplicate_definition` | `fn two() -> u8 { 2 }` and `test "two" { assert two() == 2 }` | rough edge |
| 2 | One syntax error in any file refuses all tests of the whole workspace, also of packages that do not use it | two packages, break one, `blood test` the other | rough edge |
| 3 | No `std.math.sin`; it is a method, `x.sin()` | `std.math.sin(1.0)` is unbound | documentation |
