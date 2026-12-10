# Native firearm production and reload

## Firearm production standard

Each production weapon has a stable identifier and a profile for a specific
real make, model and variant. Record a source for each reference-dependent
choice and distinguish verified details from gameplay tuning in the profile.

| Area | Per-weapon requirements |
| --- | --- |
| Identity and appearance | Use the actual model name and reference its exterior proportions, silhouette, controls, sights and markings. Author first- and third-person assets and sight alignment in UE5.8. |
| Magazine and attachments | Record supported magazine types and capacities, chamber and reserve behavior, and compatible optics, muzzle accessories and other equipment by variant. Test attachment fit, sockets, visibility and compatibility. |
| Reload and handling | Author the weapon's own hands, magazine and action animation. Distinguish empty and partial reloads when applicable. Derive the gameplay timing from reference footage and the authored animation, and synchronize the round count, sound and readiness with the corresponding animation events. |
| Trajectory and range | Give each supported weapon and ammunition pairing its own in-game trajectory, drop and effective-range behavior. Check indicator and impact agreement at near, intermediate and far points in the game. Tune damage falloff separately for gameplay and verify the distance-band transitions. |
| Heat, firing and feedback | Model weapon-specific heat buildup and cooling in the game, observable feedback, and the resulting changes in handling where supported by the design. Use per-weapon fire modes, cadence, recoil and sound. Record gameplay tuning where the real behavior has no reliable reference. |

Implement magazine, reload, attachment, firing and hit behavior in the shared
UE5.8 weapon system. Put assets and variant parameters in the profiles so a
mission can swap a loadout without changing firing code. Keep ammunition and
combat state authoritative on the server in Battle Royale.

Complete a playable profile end to end and validate equip, fire, both reload
states, interruption, compatible and incompatible attachments, distance-band
damage and heat recovery. Add a second distinct profile to verify that the same
system handles different capacities, timing and assets. Use an Unreal package
to verify animation and sound synchronization and check both offline and
host/client behavior where each weapon is supported.

## First supported models

| Stable model ID | Exterior reference | In-game use |
| --- | --- | --- |
| `M4A1` | Dark receiver and furniture, telescoping stock and flat-top silhouette. [U.S. Army Infantry News, 2014, M4 Carbine Product Improvement Program figure](https://media-cdn.dvidshub.net/pubs/pdf_40342.pdf) | Default model, including CH02's Amina branch. |
| `AKM` | Soviet fixed-stock variant, with wood furniture and a strongly curved detachable magazine. [United Nations S/2014/452, page 90, Soviet AKM photographs](https://digitallibrary.un.org/record/774605/files/S_2014_452-EN.pdf#page=90) | CH02's Yusuf clinic branch and the alternate Battle Royale lobby selection. |

The game uses a common 30-round magazine capacity for these two profiles.
Each model has an individually authored Unreal first-person silhouette. The
stock, handguard, sight profile and magazine geometry are separate exterior
render pieces. The model is created on demand for the local first-person camera
and the active one alone is shown. Asset materials and poses represent the
shapes for the game camera.

The first-person view raises a newly presented model over 0.20 seconds.
The sight view becomes available as the pose settles. Reopening the same view
after a menu keeps the previous model available immediately.

The prototype render pieces use authored opaque metal, laminate and polymer
finishes. The CH01 regression authoring entry point runs both equipment
scripts automatically. For a separately authored world, run
`scripts/ue5-author-equipment-finishes.py` and
`scripts/ue5-author-equipment-meshes.py` in the Unreal Python editor before
cooking. The packaging configuration includes `/Game/Materials/Equipment`
and `/Game/Equipment/FirstPerson` because the first-person view loads those
assets on demand. The Aden loadout diagnostic checks the cooked finishes and
the AKM's imported mesh, base color, roughness and normal map.

## First-person visual review

Open `TraversalLab` in Unreal standalone play or use the native development
package with these arguments.

```text
/Game/Maps/TraversalLab -VPEquipmentReview -windowed -ResX=1280 -ResY=720
```

Press O to choose daylight, canopy shade or the interior. Each station has a
fixed camera position and heading, and its own fixed exposure for comparing
model revisions under the same light. The capture uses the normal 92° resting
view at 1280 × 720. Press I to switch the model, U to restage the camera after
moving, and F12 to capture after the view settles. The PNG filename includes
the active model, station and EV. Once a 1280 × 720 PNG decodes successfully,
the review tool saves an adjacent JSON receipt with the image checksum, camera,
exposure, graphics settings, engine version and packaged source SHA when available.

Place one PNG and its JSON for each model at each station in a review folder.
Run the following from the repository to check the six images and record their
SHA-256 hashes. Keep a folder per build and graphics configuration.

```powershell
node scripts/verify-native-equipment-review.cjs path/to/capture-folder
```

Add the earlier capture folder as a second argument to compare revisions. The
report checks the earlier cameras and graphics settings, then indicates which
of the six PNG files have identical bytes.

For a Win64 review, add `--package path/to/Windows/BUILD_INFO.json`. The verifier
requires all six candidate capture receipts to match that package's full source
SHA. It also checks for separate viewpoints at the three lighting stations.

The room and canopy are development fixtures. Movement and view transitions
can be inspected with normal PC inputs. The screenshot excludes Slate UI and
uses the game viewport. Record motion separately from the same viewport.

### Compare rendered pixels side by side

The game development tools can turn two verified capture folders into one
offline HTML report. It embeds the baseline, candidate and difference image for
each station and model and writes the original PNG hashes and pixel counts to
standard output. Install the repository's locked development tools before use.

```powershell
npm ci --prefix tools/game-dev --ignore-scripts
node tools/game-dev/equipment-visual-report.mjs path/to/candidate path/to/baseline `
  --package path/to/candidate/Windows/BUILD_INFO.json `
  --baseline-package path/to/baseline/Windows/BUILD_INFO.json `
  --output dist/equipment-review.html
```

For editor captures, omit the corresponding package argument. The report uses
8-bit sRGB samples. Its brightened difference view and the count of pixels
changed by at least 8/255 help locate visual changes. Inspect the paired views
for exposure, temporal noise and discontinuities before judging a change.

### 2026-12-05 prototype observations

The packaged UE 5.8 build at `c427c3dcc660` showed an oversized upright part on
the AKM blockout and engine checker shading on both models in Traversal Lab
daylight. The reference session used the existing loopback loadout selector to
present the two models. A second pass in the older BR development scene
showed clipped highlights under the field lamp. Use the Traversal Lab daylight
images for the geometry comparison and the field-lamp image to document that
specific exposure result. Island lighting, hand contact and installed-build
performance remain to be measured.

### Laminate exterior draft

Use the Blender authoring script to create the three solid, render-only
laminate pieces for the AKM prototype. The shapes and grain are project-original
art. Their proportions use the game's existing visual blockout and the
fixed-stock laminate appearance recorded above.

```powershell
$blender = (Get-Content .tools/paths.json -Raw | ConvertFrom-Json).blender
& $blender --background --factory-startup --threads 3 --python-exit-code 1 `
  --python scripts/blender-author-akm-visual-furniture.py -- dist/akm-laminate
```

Use a fresh output directory. The editable `.blend` and textured `.glb`
retain three separate pieces. The FBX joins the pieces into one static mesh
with 396 triangles, one material slot and a shared origin at the existing
first-person model pivot. The FBX and 512 × 128 base-color, roughness and
normal textures are authoring inputs under `Unreal/Veilpoint/ContentSource/EquipmentLaminate`
along with the editable Blender file and source receipt.

The Unreal author verifies the source-file hashes and texture dimensions before
importing. It converts the FBX axes and checks the mesh's full bounds, triangles,
UVs, material slot and absence of simple collision before saving the mesh and
its textured material. The linear grayscale
roughness varies along the laminate grain and gives the exposed ends a separate
finish. Color, roughness and the tangent-space normal share the grain pattern
across the side UV seam. The UE author flips
the normal map's green channel from the Blender and glTF convention on import.
The first-person AKM view replaces three blockout pieces with that mesh at identity
relative to the pivot. Blockouts remain available for early editor sessions.
F12 review and the Aden diagnostics require the authored mesh and material maps
for AKM. Compare scale, seams and material response at the three review stations
before finalizing the geometry.

The game development tools workflow repeats the Blender export on Linux and
Windows, reopens the tracked and regenerated sources, and validates the GLB.
Its `dist/game-assets/akm-laminate` artifact includes the fixed preview, round-trip
receipt and Khronos report. The Unreal gameplay and Windows packaging checks
run through the private native build controller after review and merge.

### Metal and polymer surface detail

The opaque first-person metal and polymer materials share a project-authored
256 × 256 linear texture with independent metal grain, molded polymer grain and
broad roughness masks. `build-equipment-surface.py` generates the repeating tile
as part of Unreal authoring. The texture uses wrapped addressing and averaged
mips. The metal repeats every 8 cm and the polymer every 10 cm. The first-person
components supply their XYZ scale to the local-space projection, so stretched
blockout pieces retain the same detail scale and the finish follows each piece
during movement. Aden's station finish uses the same projection and keeps its
own texture, parameters and scale.

The six Traversal Lab review captures require the authored surface texture on
both models. Compare the same areas in daylight, shade and interior lighting.
Inspect the highlight shape, grain stability during movement, and the join
between the AKM laminate and metal. Record the packaged revision and shader or
frame measurements with the captures when evaluating render cost.

### Unreal material swatch review

Run `tools/game-dev/ue5-review-equipment-surfaces.py` using Unreal's
`-ExecutePythonScript` in an isolated Editor project containing the authored
`/Game/Materials/Equipment` assets. The script opens a temporary review level
and renders the same flat and curved swatches with the original constant
parameters and the textured finishes, under three fixed light combinations.

Each run writes six 1280 × 720 PNGs and `review.json` to a new folder under
`Saved/Automation/EquipmentSurfaceReview`. The receipt records the camera,
lighting, image hashes and compiled material shader statistics. Use the
Traversal Lab steps above for the packaged first-person gameplay views.

## Shared first-person motion

Starting and stopping adds a small amount of inertia to the visible
first-person model. The pose uses the character's resolved ground velocity
and settles at a steady pace. Landing uses its own pose, and the forward
motion fades as the model raises or clears an obstruction.

Reload times, range, distance damage, heat and reserve limits are gameplay
parameters in `VPWeaponRules.h`. Story encounters assign a partly loaded
magazine from their scripted supply. In the Battle Royale lobby, both models
start with a full magazine and eighteen reserve rounds. The server confirms the
selected model and locks the choice once a player is ready. The model and
magazine state replicate to that player's client.

## Shared ammunition and reload

One accepted shot decrements both the total-ammunition field (`Charges`) and
the number loaded. An empty magazine requires a reload even with reserve
ammunition.

R requests a reload without sending client counts, amounts or deadlines. The
server checks the current story/BR phase, life state, magazine invariant and
available reserve. The weapon profile distinguishes partial and empty
magazines. Reloading fills the magazine from the existing total. Repeated R
leaves an active timer intact. Waiting/completed rounds, death, full magazines,
empty reserve and an open local PC menu reject a reload. Death/round end cancel
an in-progress reload without crediting rounds. An offline pause freezes world
time; an online menu does not pause the server.

Accepted shots also accumulate heat and use hit distance to look up gameplay
damage. The server blocks shots during overheating until the weapon has cooled
to the profile's resume threshold. The HUD shows magazine and reserve counts,
reload time or the cooling state. Heat telemetry is owner-only and cools
according to synchronized server time from the last shot. Retrying an Aden
encounter resets the weapon state with the encounter loadout.

`VPWeaponRules.h` is the production numeric gate compiled in host CI. Tests
cover the two models' magazine and reserve bounds, malformed counts, authority,
life, phase, reload differences, ammunition conservation, heat lock and
distance falloff. The Windows Aden diagnostic checks first-person model selection
and checkpoint restoration, both M4A1 R timers, the AKM partial R timer and a
live shot's ammo and heat. The Coast diagnostic starts and repeats reload
through R, rejects a shot during reload and waits for the timer to finish.

A server-timed reload animates the model's magazine pivot. Empty reloads
include additional movement and an accepted shot briefly moves the rig.
Holding the right mouse button raises the sights and narrows the local view.
Reloading, sprinting and contact with a close surface lower the rig. The
exterior pieces have no collision. The existing server checks determine hits
and cover.

Final first-person meshes, third-person assets, hand animation, audio, chamber
state, attachment fit and projectile drop are pending production work.
