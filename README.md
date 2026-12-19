# MyAI MegaHack 1.0

A Windows x64 Geometry Dash mod built on the Geode SDK.

## Target

- Windows 10/11 x64
- Geometry Dash 2.2091 (target declared in `mod.json`)
- C++23
- Geode SDK 6.1.0

> Compatibility is not yet verified in-game. The first milestone is a clean Geode load/build. A successful CI build does not by itself prove runtime compatibility with a locally installed Geometry Dash build.

## Current milestone

- Geode mod entry point and startup logging
- Central module registry with explicit capability states
- Initial feature catalogue
- CMake project and GitHub Actions build workflow

The catalogue currently marks gameplay features as **Unavailable**. No feature is exposed as working until its actual implementation and compatibility tests exist.

## Build

Install the Geode CLI and a compatible Geode SDK, then run:

```bat
BUILD.bat
```

Or use the CLI directly:

```sh
geode build
```

For CI, push to GitHub or run **Actions → Build MyAI MegaHack → Run workflow**. The workflow uploads the generated `.geode` file as an artifact.

## Install

After a successful build, install the resulting `.geode` file through Geode's mod installation UI. Do not copy the source folder into the mods directory.

## Project layout

- `src/core` — module registry and core services
- `src/modules` — gameplay feature implementations (next milestone)
- `src/ui` — in-game menu (next milestone)
- `src/hooks` — version-checked hooks (next milestone)
- `include` — shared public headers
- `resources` — UI assets
- `tests` — offline tests
- `.github/workflows` — CI build

## Safety and compatibility

Hooks must use Geode's supported hooking APIs and verified bindings. No hard-coded game addresses, blind pointer dereferences, or external DLL injection are used. Unsupported or unverified features stay unavailable.
