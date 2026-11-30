# PlanetSim

A sandbox rocket building and spaceflight game in Unreal Engine 5.8, set in the real Solar System at 1:1 scale.

- Design: [docs/GDD.md](docs/GDD.md)
- Architecture: [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
- Third-party code: [ThirdParty/SebLague/NOTICE.md](ThirdParty/SebLague/NOTICE.md)

## Status
Phase 0/1. The orbital-mechanics library `Source/AstroCore` and its standalone tests are in place. The Unreal project gets created once UE 5.8 is installed.

## Prerequisites
- Unreal Engine 5.8 (Epic Games Launcher)
- Visual Studio 2022 with the "Game development with C++" workload and a Windows SDK
- git + git-lfs

## Build and run the AstroCore tests
These need only Visual Studio 2022, not Unreal. From the project folder in PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File Tools\AstroTests\build_tests.ps1
```

The script builds `Intermediate\AstroTests\AstroTests.exe` with MSVC and runs it. It exits with a non-zero code if any test fails.
