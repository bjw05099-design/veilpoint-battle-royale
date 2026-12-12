# Native water contact

Water Lab is an Unreal 5.8 development level at `/Game/Maps/WaterLab`. It contains two still-water tanks and a controlled-current channel. Open the level in the Editor and use Play In Editor. In a targeted Win64 Development package, launch `Veilpoint.exe /Game/Maps/WaterLab`.

| Input | Action |
| --- | --- |
| WASD and mouse | Walk the observation deck and look around |
| 1, 2, 3 | Go to the light, ballasted or current station |
| F | Nudge a visible float within reach |
| Middle mouse button | Mark a visible hit surface |
| T at station 3 | Toggle the channel current |
| F6 | Restart the level and reset the floats |
| Esc | Open the desktop menu |

## Physical and visual inputs

`AVPWaterVolume` defines a finite basin with a level surface, a density and a horizontal current. Use a centred 100 cm XY plane for its surface. The level supplies the basin walls, floor and bumper collision. An `AVPFloatingProp` combines the shared Chaos prop with `UVPBuoyancyComponent`. The component can also be added to an actor with a simulated single-body primitive root. Assign the basin and enter the centred hull's dimensions after mesh scaling.

The component clips 16 columns of the displacement box against the basin, including its sides and bed. Each wet segment applies the weight of the displaced water and a force opposing its water-relative point velocity. Applying forces at the wet centroids lets Chaos resolve rocking, translation and contact with the bumper. The authority applies the forces in the pre-physics tick. The shared prop carries the rigid-body movement. [NASA displacement reference](https://www.grc.nasa.gov/www/k-12/WindTunnel/Activities/ArchAnswer5.html) · [Epic UE 5.8 force API](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/UPrimitiveComponent/AddForceAtLocation?application_version=5.8)

| Fixture property | Value | Basis |
| --- | --- | --- |
| Fresh water density | 1,000 kg/m³ | Nominal lab value [NASA density reference](https://www1.grc.nasa.gov/beginners-guide-to-aeronautics/thrust-question-2/) |
| Sealed hull | 80 × 50 × 24 cm, 96 L | Authored cuboid with matching simple collision |
| Light and ballasted variants | 24 and 60 kg | Authored masses giving 6 and 15 cm of upright draft |
| Flow speed | 38 cm/s | Controlled lab setting |
| Horizontal and vertical drag rates | 2.8 and 6 s⁻¹ | Tuned against the repeated nudge and settling trials |
| Surface optics | Water-like specular response, depth attenuation and small metric ripples | Authored Single Layer Water material with a planar waterline |

The reusable `/Game/Materials/Water/M_StillWater` uses a specular value of 0.255. An index of refraction near 1.333 gives about 2% normal-incidence reflectance in air. Absorption, scattering and ripple amplitudes are artistic inputs. The reflection and refraction normals move across the fixed surface plane. [NIST water refractive index](https://www.nist.gov/publications/index-refraction-liquid-water) · [Epic Single Layer Water material API](https://dev.epicgames.com/documentation/en-us/unreal-engine/API/Runtime/Engine/UMaterialExpressionSingleLayerWa-?application_version=5.8)

## Authoring and verification

The level and materials are checked in. To regenerate them, back up the Water Lab map and its material folders from a separate authoring worktree. Compile `VeilpointEditor` and run `scripts/ue5-author-water-lab.py` using the Editor's `-ExecutePythonScript` argument. The script authors the assets, reopens the level, checks the three float-to-basin references and runs Map Check.

Use the installed Unreal 5.8 tools to stage a local lab build from the repository root.

```powershell
$engine = 'C:/Program Files/Epic Games/UE_5.8'
$project = (Resolve-Path 'Unreal/Veilpoint/Veilpoint.uproject').Path
& "$engine/Engine/Build/BatchFiles/RunUAT.bat" BuildCookRun "-project=$project" -noP4 -platform=Win64 `
    -clientconfig=Development -build -cook -map=/Game/Maps/WaterLab -stage -pak '-ubtargs=-MaxParallelActions=2'
& './scripts/test-native-water-lab.ps1' -WindowsDirectory Unreal/Veilpoint/Saved/StagedBuilds/Windows `
    -EvidenceDirectory dist/water-lab-evidence
```

The test runs at fixed game rates of 30, 60 and 120 updates per second. The allowed draft error is 0.75 cm after settling. The tilt must recover to within 1.25°. After a valid nudge, the light float must move 13–32 cm and slow below 4 cm/s. In the current, the float must approach 38 cm/s and then report contact and a stop at the physical bumper. Every run records the channel motion at 0.1 second intervals. The 60 Hz run also reads back the light float, the drifting float and the stopped float. Desktop play and variable-rate GPU profiling are separate from those fixed-rate measurements.
