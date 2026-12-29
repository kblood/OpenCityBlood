# Decisions

## Picture, input and sound: our own small C host (Direct3D 11) called through Blood's FFI
Tried on Windows 10 with Blood 0.0.25 (2026-12-29):

| Tried | Result |
| --- | --- |
| hello world, tests, `blood build` | all work (Clang 19.1.5, lld-link, MSVC 14.39, SDK 10.0.22621) |
| Blood's `ui` package | works (a window with widgets, on Direct3D 12) but it is 2D: there is no way to draw our own 3D pass |
| `extern service` to our own C file, `ffi:` in package.blood | works, including repr(C) vertex arrays |
| Lit 3D boxes with shadows, sky and HUD through that host | works; screenshot checked |

So SDL/GLFW/wgpu-native and WebAssembly were not needed. The host links only libraries that ship with Windows
(d3d11, dxgi, d3dcompiler, user32, gdi32, winmm, windowscodecs, ole32); `stb_vorbis` decodes OGG.
The price: the port runs on Windows only, and the shaders are HLSL inside `native/oc_host.c`.

## One package, one namespace per system
A Blood workspace of many packages was tried: one syntax error anywhere in the workspace refuses every test, so
it gives no isolation. We use one package and test in a private copy (`tools/test.sh`).

## The contract is in the root namespace
From `namespace oc.fuel`, items of `namespace oc` are not visible unqualified, items without a namespace are.
