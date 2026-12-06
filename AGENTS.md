# VEILPOINT development continuity

## Codex and Work

- Allocate about 90% of project effort to Codex and 10% to Work. Use Codex for
  source changes, Unreal implementation, code review, tests, and build
  verification. Use Work for planning and reference research.
- Carry planning decisions into Codex with their scope, source links, and
  acceptance criteria. Start implementation from the latest `main`, review open
  pull requests for overlapping work, and use GitHub to record the changes and
  validation results. For an existing fix, verify its current branch before
  opening a new pull request.
- Use available Codex capacity for development. When limits are visible,
  check the remaining five-hour and weekly allowance before a large increment
  and at validation milestones. Leave enough allowance to complete the
  current increment, verify it and record a clear handoff before starting
  another large one.

## Production development

- Follow the [Aden island open-world development standard](docs/ADEN_ISLAND_OPEN_WORLD.md)
  for task selection, map scope, missions and release acceptance. It supersedes
  the standalone campaign and full-city plans.
- Build one continuous island from selected key areas of Aden, targeting
  **100 km²**. Preserve supported **1:1** dimensions, terrain, road alignment
  and relative civilian layout inside retained areas. Record original
  coordinates and island transforms, and identify authored connections.
- The standalone story campaign, story-first release, and 12-chapter,
  12-hour targets are retired. Author any new narrative as in-world open-world
  missions with exploration before and after. Separate Battle Royale and team
  multiplayer are outside the active release plan.
- Deliver photorealistic graphics in play with an installed Windows base
  game of **less than 100 GB**. Measure cooked builds as content grows and
  verify the complete installed release candidate against the byte limit
  defined in the open-world standard.

- Unreal Engine 5.8 in `Unreal/Veilpoint` is the only production runtime and
  development target for the open world. Add playable features and release
  builds through Unreal. Browser and WebView2 prototypes
  are historical references and legacy regression fixtures.
- Author all game scenes directly in the Unreal project, including cinematics,
  in-world broadcasts, lighting, character animation and visual effects. Do not
  use Higgsfield or other external generative media services for VEILPOINT.
  Use source data and supporting tools for asset preparation and validation
  before assembling, rendering and testing the game in Unreal.

- Preserve Windows PC keyboard/mouse controls, F interaction, and middle-click
  marking. Prioritize the playable island, streaming, performance and reusable
  Unreal foundations across movement, animation, materials, physics, gameplay
  and graphics. Choose the next increment against the open-world milestones.
- Use observable references for visual scale, proportion, lighting and surface
  response. Author firearm exteriors, first-person animation and sound and
  visual effects for on-screen presentation. Tune shared weapon behavior as
  game rules with responsive input and consistent feedback.
- Develop weight, contact, and motion through Unreal physics and animation.
  Resolve surface contact, foot placement, transitions and camera continuity
  together. Author physically based textures and materials at consistent world
  scale. Evaluate them in the playable scene with representative lighting,
  shadows, reflections and exposure.
- Verify affected areas in the playable Windows build. Use repeatable
  screenshots and motion captures for visual changes, representative Unreal
  movement and collision checks for physics, and frame measurements for
  rendering performance changes. Record the scope each check actually covers.
- When the Windows desktop is available, open the affected level in Unreal
  Editor and work with the scene and its assets in the editor. Play the changed
  area with mouse and keyboard. Check the affected controls again in the
  standalone Win64 build and record what you observed in both viewports.
- Map implementation covers playable Unreal levels, sourced terrain and
  geometry, traversal and collision. Pause development on the field map,
  regional atlas, minimap and their controls, pins and display layers until
  the user resumes map interface work.
- Keep dialogue, cinematics, objectives and choices in mission content. Test
  mission entry, save/resume and return to exploration in the same world.
  Use existing playable scenes for regression checks of reused systems,
  including checkpoint compatibility.
- Develop shared world and gameplay physics to the [native physics production standard](docs/NATIVE_PHYSICS_STANDARD.md).
  Use measured physical references where available and verify representative
  motion and collisions in the playable Unreal project.
- Develop gameplay firearms against the [native firearm production standard](docs/NATIVE_WEAPON_RELOAD.md#firearm-production-standard).
  Keep shared weapon behavior separate from each firearm's assets and data so
  missions and free exploration can reuse it.
- Use [the model work allocation guide](docs/MODEL_WORK_ALLOCATION.md) when
  choosing or scoping development work. Use the model and reasoning level
  selected for the session when available. Use Sol 6.2 High as the default
  and minimum reasoning level for Sol development. Explicitly requested work
  takes priority. Use the guide's task criteria when a setting is not visible.
- Use registered real-world sources for selected civilian areas. Preserve
  provenance and mark gaps in elevations, buildings and historical evidence.
  Keep synthetic test fixtures in the developer lab and exclude restricted
  facility interiors and operational details from production inputs.
- Read `docs/GAME_DEV_TOOLCHAIN.md` before asset or native-build work. Prefer the
  installed Blender, geometry/GIS, validation and profiling tools when applicable.
  Portable tool locations live in ignored `.tools/paths.json`; dependencies are
  isolated in `tools/game-dev/node_modules` and `.tools/asset-python`.
- Derive loading-hall assets from the production `harborPassage` geometry through
  `scripts/export-harbor-blender-recipe.cjs`; run the actual Blender/GLB checks.
  Do not add these development dependencies to the offline game runtime.
- A tool installed on this development host is not installed on the user's PC.
  Agent-desktop is a local CLI/stdio MCP server, not an automatic remote connection.
  Check its real platform capabilities before any desktop operation.
- Native PC jobs use the separate private build controller and a full commit SHA
  already merged to the game main branch. Never register a personal PC runner in
  this public repository or run unreviewed pull-request code on it. Use
  `open-world-package` for the AdenIsland release candidate when the startup
  level is ready. Use the existing `author-package` for CH01 regression only.
  See the [Windows build guide](docs/GAME_DEV_TOOLCHAIN.md#오픈월드-패키지).
- Keep Unreal 5.8 compatibility. Preserve separate evidence for tool installation,
  asset export, native compilation, packaged files, actual game launch and GPU
  measurements. Record island area, installed bytes, visual quality and
  target-hardware frame times with evidence appropriate to each claim.
