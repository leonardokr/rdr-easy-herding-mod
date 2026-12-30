# RDR Easy Herding (`RDR.EasyHerding.asi`)

Standalone, zero-dependency C++17 ASI mod for **Red Dead Redemption (PC x64)** that keeps cattle herds tight behind the herd leader, prevents stampedes and stragglers, and ensures you never lose a single cow during herding missions and ranch chores.

## Features

- **Automatic Herd Detection:** Dynamically detects active cattle herding missions and ranch chores via RDR1's native `gohSquadHandler` (`cows*_squad`, `straggle_squad`, `return_squad`, `goal_squad`) and herd blips — completely inactive during free-roam outside herding.
- **Guide Leader to Objective:** Automatically reads the active mission destination blip (`BLIP_OBJECTIVE` / `BLIP_CHECKPOINT_GENERIC`) or your custom map waypoint (`BLIP_SET_MAP_DESTINATION`) and steers the herd leader straight toward it using pace matching (trots when you ride close, walks calmly if you lag behind, and pauses if you fall far back so the herd never outruns you).
- **Follow Leader (Keep Herd Tight):** Automatically identifies the herd leader (`BLIP_HERD_MAIN` / squad leader), gently guides drifting cattle back with native `TASK_GO_NEAR_ACTOR`, and safely regroups stuck or bolting cows behind the leader at exact terrain height (`FIND_GROUND_INTERSECTION`). Never pulls cattle that have already reached `goal_squad`.
- **Anti-Stampede & Straggler Recall:** Disables panic/weapon reactions on herd cattle and immediately recalls any cow entering `straggle_squad` or `return_squad`.
- **Immortal Herd:** Keeps all herd cattle invulnerable with full health and stamina so no cow is ever lost to cliffs, lightning, predators, or collisions.
- **Compact Auto-HUD & Universal `F7` Controls Menu:**
  - **`F7`:** Context-aware universal menu key — opens Easy Herding's interactive menu while herding (Arrows to navigate, `Space`/`Enter` to toggle checkboxes, cycle follow radius, or regroup the herd immediately, `Esc`/`F7` to close), while automatically yielding `F7` to Easy Gambling at tables and Animal Tracker in free-roam.
- **Bilingual (`en_US` / `pt_BR`) & Themeable (`neutral` / `western`)** via `RDR.EasyHerding.ini`.

## Installation

Copy the built release files into your Red Dead Redemption root directory (alongside `RDR.exe` and an ASI loader such as Ultimate ASI Loader / `dinput8.dll`):

- `RDR.EasyHerding.asi`
- `RDR.EasyHerding.ini`
- `RDR.EasyHerding/lang/*.json`
- `RDR.EasyHerding/themes/*.json`

## Building

```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
.\build\Release\test_easy_herding.exe
```
