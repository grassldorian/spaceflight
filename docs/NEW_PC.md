# Moving PlanetSim to the new PC

Written 2026-12-15, for the move to the PC with the RTX 5070 (about 2026-12-17). For the owner and for the agents who help on the new PC. The project overview is [`HANDOFF.md`](HANDOFF.md).

---

## What travels how

| What | Where it is | How it gets to the new PC |
|---|---|---|
| Code, shaders, tools, docs | `Source`, `Shaders`, `Tools`, `docs` | GitHub (clone) |
| Game data: parts, crafts (yours too: `Data/Crafts`), planets, the home planet's map, weather | `Data` (without `Data/Raw`) | GitHub (Git LFS for the big files) |
| Unreal assets: materials, parts, the FC-1, the launch site, trees, **the four capsule interiors** (`Content/PlanetSim/Parts/SM_pod_*_cabin`) | `Content` | GitHub (Git LFS) |
| Design pictures (capsule interiors, parts sheet, fighter, effects) | `docs/pictures` | GitHub |
| Downloads and Blender exports (2.7 GB) | `Data/Raw` | **USB drive** |
| Your flights (autosave, quicksave) | `Saved/Saves` | **USB drive** |
| Your Engine Lab design | `Saved/EngineLab` | **USB drive** |
| Your settings, key bindings, stick buttons | `Saved/Config/WindowsEditor/GameUserSettings.ini` | **USB drive** |
| All pictures taken so far (950 MB, optional) | `Saved/Shots` | USB drive, if you want them |
| The agents' memory notes | `%USERPROFILE%\.claude\projects\C--Claude-Planet-Sim\memory` | **USB drive** |
| The repository's commit name and address | `.git/config` of the project (not cloned) | Write down, set again (step 3) |

Nothing else is needed: `Intermediate`, `Binaries`, `DerivedDataCache` and the rest of `Saved` are rebuilt on the new PC.

---

## 1. On the old PC, before the move

1. Make sure everything is on GitHub: in the project folder, `git status` shows nothing to commit and `git log -1 origin/main` shows the same commit as `git log -1`.
2. Copy what isn't on GitHub to a USB drive with 8 GB free or more (PowerShell; change `E:` to the drive's letter):

```powershell
$to = 'E:\PlanetSim-move'
robocopy "C:\Claude\Planet Sim\Data\Raw" "$to\Data\Raw" /E
robocopy "C:\Claude\Planet Sim\Saved\Saves" "$to\Saved\Saves" /E
robocopy "C:\Claude\Planet Sim\Saved\EngineLab" "$to\Saved\EngineLab" /E
robocopy "C:\Claude\Planet Sim\Saved\Config\WindowsEditor" "$to\Saved\Config\WindowsEditor" GameUserSettings.ini
robocopy "$env:USERPROFILE\.claude\projects\C--Claude-Planet-Sim\memory" "$to\claude-memory" /E
git -C "C:\Claude\Planet Sim" config --local --get-regexp "^user\." > "$to\git-identity.txt"
```

Optional, all pictures so far: `robocopy "C:\Claude\Planet Sim\Saved\Shots" "$to\Saved\Shots" /E`.

(robocopy returns 1 when it copied files: that is success, not an error.)

---

## 2. Install on the new PC

1. **NVIDIA driver**, the current one (RTX 50 cards need version 570 or newer). The old PC's driver was on Unreal's warning list, which is why a warning box came up at every start; with a current driver it should be gone.
2. **Epic Games Launcher**, then **Unreal Engine 5.8** from its Library tab. Any drive works: the tools find it through the launcher (`Tools/find_engine.ps1`). If it ever isn't found, set `PLANETSIM_UE_ROOT` to the folder that holds `Engine`.
3. **Visual Studio 2022 Community** with the workload **Game development with C++**, and in its details the newest **MSVC v143** build tools and a **Windows 11 SDK**. (The old PC builds with MSVC 14.44.)
4. **Git for Windows** (it brings Git Bash and Git LFS), then once: `git lfs install`.
5. **GitHub CLI** (`gh`), then `gh auth login` with your account.
6. **Python 3.11** (python.org, tick "Add python.exe to PATH"), then:
   `python -m pip install numpy pillow scipy opencv-python fonttools`
7. **Blender 4.2 LTS** in its default folder (`C:\Program Files\Blender Foundation\Blender 4.2`).
8. **Claude** (the desktop app), with Claude Code.

---

## 3. Get the project

Keep the same folder, `C:\Claude\Planet Sim`: the docs and commands use it, and the agents' memory is filed under that path.

```powershell
New-Item -ItemType Directory -Force C:\Claude
gh repo clone spaceflight "C:\Claude\Planet Sim"
```

(`gh repo clone spaceflight` takes the repository from your own account.) This downloads about 2 GB, most of it the home planet's map in Git LFS.

Then copy back from the USB drive:

```powershell
$from = 'E:\PlanetSim-move'
robocopy "$from\Data\Raw" "C:\Claude\Planet Sim\Data\Raw" /E
robocopy "$from\Saved" "C:\Claude\Planet Sim\Saved" /E
robocopy "$from\claude-memory" "$env:USERPROFILE\.claude\projects\C--Claude-Planet-Sim\memory" /E
Get-Content "$from\git-identity.txt"
```

The last line shows the commit name and address the repository used (a private GitHub "noreply" address). Set the same two again, in the project folder:

```powershell
git -C "C:\Claude\Planet Sim" config user.name "<the name shown>"
git -C "C:\Claude\Planet Sim" config user.email "<the address shown>"
```

---

## 4. First start

In Git Bash, from `C:/Claude/Planet Sim`:

1. **Build:** `powershell -ExecutionPolicy Bypass -File Tools/ue.ps1 build`. It must end with `Result: Succeeded`. The first build compiles everything (a few minutes to half an hour).
2. **Compile the shaders once:** `powershell -ExecutionPolicy Bypass -File Tools/warm_shaders.ps1`. The game opens in a small window and closes by itself when the clouds draw. On the old PC the first compile of everything took about an hour; a faster processor needs less. Starting the game straight away works too, but things look grey and checkered until their shaders are ready.
3. **Play:** `powershell -ExecutionPolicy Bypass -File Tools/ue.ps1 game`. In Settings, choose **High** or **Epic**: your copied settings still say Low. Plug in the flight stick and move it once; it sends nothing until it is touched.
4. **Tests** (the agents can do this): `Tools/AstroTests/build_tests.ps1` (167 tests, about a minute) and `Tools/ue.ps1 test` (242 tests, 20-40 minutes on the old PC). All passed at the move.

If the build complains about a missing SDK or toolset, open the Visual Studio Installer and add what it names.

---

## 5. For the agents: what changes with the new PC

- **The engine path.** It is no longer `G:\UE\UE_5.8`. Use `Tools/ue.ps1 game` to start the game; `ue.ps1` prints where it found the engine. Never modify the engine folder, wherever it is.
- **The driver warning** was a property of the old PC (driver 576.02 on the GTX 1060). Check the first `-game` start: if no box appears, stop telling the user to click one away, and update `CLAUDE.md` and `WORKFLOW.md`.
- **The frame budget needs a new reference.** Medium at 16.6 ms on the GTX 1060 can no longer be measured. Until the user decides the new targets (which preset and resolution they play at, and whether Low and Medium must still suit a GTX 1060 class card):
  - keep Low and Medium as they are, and don't make them heavier;
  - re-take the frame-time scenes of `HANDOFF.md` section 7 on the new PC once, as the new baseline;
  - measure High and Epic at the user's monitor resolution, aiming at 60 fps. These were built for this card and never checked on it: the clouds' High/Epic (one ray per pixel: 13-23 ms on the GTX 1060) first.
- **Still waiting on the user:** Lumen, virtual shadow maps or ray tracing for High/Epic (more shader permutations and compile time).
- **Shader compiles** are cached outside the project by Unreal; the first runs on the new PC are slow, so warm up before timing anything.
- **The capsule interiors** are Unreal assets now (`SM_pod_c1_cabin`, `SM_pod_c19_cabin`, `SM_pod_c50_cabin`, `SM_pod_lc2_cabin`), not shown in the game. Their sources are `Tools/Blender/cabin.py` and `cabin_kit.py`; putting them in the game is `CABIN.md` step 1, which waits on the user.
