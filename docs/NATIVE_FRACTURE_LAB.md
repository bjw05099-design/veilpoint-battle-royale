# Native panel fracture

Open `/Game/Maps/FractureLab` in the Unreal 5.8 Editor and use Play In Editor. A targeted Win64 Development build starts the fixture with `Veilpoint.exe /Game/Maps/FractureLab`. The two benches use identical acrylic panes and rigid drop weights.

| Input | Action |
| --- | --- |
| WASD and mouse | Walk around the benches and look |
| 1 and 2 | Go to the low or high drop bench |
| F | Aim at the release control and drop the weight |
| Middle mouse button | Mark a visible hit surface |
| F6 | Restart both benches |
| Esc | Open the desktop menu |

## Authoring and material inputs

The reusable `VPBreakablePanel` swaps the intact shape when the authoritative Chaos contact reports a sufficient impulse along the panel's normal. It spawns the authored fragments as individual Chaos bodies so they can land and settle in the tray. Fragment meshes, centres, mass and contact material are editable. The intact pane state is replicated and each spawned fragment carries its initial mesh and mass along with rigid-body movement. The drop-bench proof is a standalone scenario.

The authoring script partitions a 120 × 80 × 1.2 cm sheet into 12 closed prisms. Unreal Geometry Script generates the meshes and one simple convex hull per piece. The fragments have a small clearance at their edges. Their masses sum to the intact pane's approximately 13.71 kg using 1,190 kg/m³ density. The acrylic finish uses authored edge reflection and translucency. [POLYVANTIS acrylic sheet data](https://www.plexiglas.de/files/plexiglas-content/pdf/technische-informationen/232-25-EN-PLEXIGLAS-Optical-0Z024.pdf)

The 20 N·s fracture threshold, allocation of impulse by distance from contact and fragment damping are gameplay tuning. Thin fragment bodies use 16 position and 8 velocity solver iterations for contact with the tray and with other fragments. The standalone lab limits its Chaos scene to 1/120-second substeps. Chaos computes the 8 kg weight's impact from its actual fall and contact. [Epic Unreal 5.8 component hit API](https://dev.epicgames.com/documentation/en-us/unreal-engine/BlueprintAPI/Collision/OnComponentHit?application_version=5.8)

## Repeatable verification

To regenerate the assets, move the Fracture Lab level and asset folder to a backup in a separate authoring worktree. Compile `VeilpointEditor`, then run `scripts/ue5-author-fracture-lab.py` with `-EnablePlugins=GeometryScripting -ExecutePythonScript="..."`. The script saves the map, reloads the panel mesh references and runs Map Check.

```powershell
$engine = 'C:/Program Files/Epic Games/UE_5.8'
$project = (Resolve-Path 'Unreal/Veilpoint/Veilpoint.uproject').Path
& "$engine/Engine/Build/BatchFiles/RunUAT.bat" BuildCookRun "-project=$project" -noP4 -platform=Win64 `
    -clientconfig=Development -build -cook -map=/Game/Maps/FractureLab -stage -pak '-ubtargs=-MaxParallelActions=2'
& './scripts/test-native-fracture-lab.ps1' -WindowsDirectory Unreal/Veilpoint/Saved/StagedBuilds/Windows `
    -EvidenceDirectory dist/fracture-lab-evidence
```

The test checks the intact collision and intact low drop. The high drop must clear the intact collision, produce 12 live convex bodies, preserve the authored mass and settle the debris in the tray. By ten seconds after release all fragments must stay below 5 cm/s for at least 0.6 seconds. It repeats at 30, 60 and 120 game updates per second. The 60 Hz run captures the intact pane, moving pieces and settled pieces.
