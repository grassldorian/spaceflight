# PlanetSim

A sandbox rocket building and spaceflight game in Unreal Engine 5.8, set in the real Solar System at 1:1 scale.

- Design: [docs/GDD.md](docs/GDD.md)
- Architecture: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- Third-party code: [ThirdParty/SebLague/NOTICE.md](ThirdParty/SebLague/NOTICE.md)

## Status
Phase 0 (setup) is done; Phase 1 (orbital core and universe) is next.
- `PlanetSim.uproject` has five modules, listed below.
- The orbital-mechanics library has 37 tests, which run standalone and as Unreal automation tests.

## Prerequisites
- Unreal Engine 5.8
- Visual Studio 2022 17.14+ with the "Game development with C++" workload and a Windows SDK
- git + git-lfs

## Modules
| Module | Type | Purpose |
|---|---|---|
| `AstroCore` | Runtime | Plain C++20 orbital maths, no Unreal types |
| `PlanetSimShaders` | Runtime (PostConfigInit) | Maps `Shaders/` to the virtual path `/PlanetSim` |
| `PlanetSim` | Runtime (primary) | The game; `Universe/AstroConversions.h` converts AstroCore ↔ Unreal space |
| `PlanetSimEditor` | Editor | Editor tools (later phases) |
| `PlanetSimTests` | Editor | Automation tests, including the shared AstroCore cases |

## Working with the Unreal project
`Tools/ue.ps1` finds the engine on its own: from `PLANETSIM_UE_ROOT`, then the Epic Launcher's install list, then common folders on every drive (for example `G:\UE\UE_5.8`). Run these from the project folder:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 build
```

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 test
```

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 editor
```

```powershell
powershell -ExecutionPolicy Bypass -File Tools\ue.ps1 projectfiles
```

- `build` compiles the editor.
- `test` builds, then runs every `PlanetSim.*` automation test headless and exits non-zero on any failure.
- `editor` opens the editor.
- `projectfiles` generates the Visual Studio solution.

## AstroCore tests without Unreal
These need only Visual Studio 2022:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\AstroTests\build_tests.ps1
```

The test cases live in `Source/PlanetSimTests/Private/AstroCore/`. The same files compile here, through `Tools/AstroTests/TestMain.cpp`, and in Unreal, through `AstroCoreAutomation.cpp`.
