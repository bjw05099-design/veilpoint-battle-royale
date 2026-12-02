# VEILPOINT UE5.8 physics production standard

Match observable motion and contact to real-world references as closely as
the available evidence supports. Use Unreal's physics and movement systems
and keep the production Aden map at its sourced coordinates and 1:1 scale.
Store reusable physical parameters with materials and assets so chapter
changes can reuse the same behavior.

| Area | Real-world reference | Verify in Unreal |
| --- | --- | --- |
| Terrain and collision | Sourced grade, steps, curb height, surface shape and ordinary building boundaries | Across a tile seam or on a slope, feet and wheels stay aligned with the visible ground. Doorways, corners and thin blockers give consistent contact in both directions. |
| Character movement and animation | Reference cadence, stride, acceleration, deceleration, joint limits and landing motion | Compare walking, running, turning, stopping and landing on level ground and stairs. Check foot placement, sliding and camera motion during contact. |
| Props, surfaces and doors | Dimensions, mass and center of mass that suit the asset, friction, restitution and hinge limits | Check whether the object slides, tips, bounces, settles or stops as expected. Compare wet and dry surfaces where their interaction matters. |
| Vehicles | Representative mass distribution, suspension travel, grip and braking on usable road surfaces | Compare stop distance, turning and wheel contact on level and graded roads. Check barriers, curb approaches and vehicle recovery after contact. |
| Breakage and water | Reference behavior for materials such as glass and wood, and buoyancy and drag for simulated floating objects | Check fracture shape, fragment motion and settling. For floating props or vessels, compare draft, rocking and response to motion in shots where buoyancy affects play. |

For each production behavior, record the reference, the measured quantity or
observable comparison, and a repeatable test. Mark estimated inputs and
gameplay tuning where direct measurements are unavailable. Choose test
tolerances from the available evidence and the interaction being verified.

Start with a playable Aden section containing a slope or seam, a step and
a movable prop. Capture repeated passes at different frame rates and check
for visible divergence, sticking and missed collisions. Then validate each
new interaction in its actual playable context. For shared multiplayer
interactions, compare authoritative state and what a client sees when joining,
moving and colliding. Verify persistent physical state when it affects
resuming a story checkpoint.

The local character uses displacement after a grounded movement update to
advance its walking cycle. The first-person rig and Aden footstep audio read
the same cycle. Verify steady walking, a stance change mid-step, a jump and a
teleport or checkpoint recovery at multiple frame rates.
On ramps, count the part of the observed rise that follows the supporting
floor normal. Flat floor steps and capsule height corrections count only the
horizontal path. The packaged Aden diagnostic samples both directions and
vertical corrections using normals read from the actual cooked terrain.
On playable Aden terrain, each contact blends the soil and stone clips
according to the angle of the supporting surface. The clips are illustrative
and the blend follows the same slope rule used by the terrain material.
The rendered camera eases discrete steps on static support. It follows the
solved slope directly and limits any step easing to eight centimetres. A short
clearance sweep protects the view near an overhang. The movement capsule and
camera component retain their original collision and interaction coordinates.
The crouch view settles inside the shorter capsule. The camera sweep starts
from protected headroom so the visual transition remains below solid ceilings
even when the attached camera component briefly sits higher. The lab includes
a 102 cm opening and verifies refused standing under it and recovery on exit.
On open ground, the render offset compensates for the capsule's immediate
height change. The cooked lab checks view continuity at both stance changes
before any camera interpolation has advanced.

At the coastal apron's wet boundary, the fraction of the capsule footprint
over the slab blends the authored dry and wet grip and speed values. The
diagnostic samples the center, edge, dry side and airborne state.
The Coast level renders an opaque damp finish over that same apron footprint.
It blends into the surrounding paving at the edge and shares its fine-grain
texture. The diagnostic verifies the render surface has no collision and runs
Unreal's braking solver at an equal starting speed over both conditions.

`VPPhysicsProp` is a reusable Chaos rigid body for level props with a static
mesh and simple collision. Set its authored mass and physical material in
Unreal. The packaged diagnostic moves identical 12 kg artistic fixtures
across low- and high-friction laboratory pads, reads their supported position
after settling, and checks contact with a thin stop. The fixtures are
created in the separate diagnostic world during the test.
The optional centre-of-mass offset is authored in component-axis centimetres
after mesh scale. Use the body's Unreal linear and angular damping settings
to tune the rate at which it settles. The diagnostic checks the actual
centre of mass on nonuniformly scaled, rotating props and measures the effect
of each damping setting independently of gravity and contact.

`VPHingedDoor` constrains a Chaos rigid body at a fixed pivot and applies an
impulse near the handle. Author the leaf dimensions, mass, swing limit and
contact material in Unreal. Allow the hinge-side margin to clear the rotating
leaf thickness in both directions. An optional delayed closer gives the player
time to pass before enabling the angular drive. Reset checks the closed leaf
volume for blocking bodies before moving it.

Open `/Game/Maps/HingeLab` in Unreal Editor or run `PLAY_HINGE_LAB.cmd` from the
Windows Development package. Use 1–4 to select the light leaf, heavy leaf,
closer or fixed bumper, aim at the leaf and press F. F6 returns the player to
the first bay and resets the leaves. The 140 cm leaves, 24 and 54 kg masses,
limits and closer tuning are authored workshop fixtures.

The `-WorkshopLabOnly` switch on `scripts/build-native-win64.ps1` packages the
workshop for Windows Development. `scripts/test-native-hinge-lab.ps1` measures
the four bodies at fixed 30, 60 and 120 Hz game ticks. The test checks closed
capsule collision, player passage before the closer returns, actual bumper
contact, a push from the reverse side and an occupied reset. It also captures
the open passage and workshop from the 60 Hz GPU run.

The Windows Development package includes `PLAY_TRAVERSAL_LAB.cmd`. The separate
metric course uses the same character movement and Chaos prop actors as the game.
Walk up the seven steps on the left or take the ramp on the right to reach the
same 112 cm elevation. Step onto the horizontal carrier at either dock. The
carrier accelerates and brakes at the ends, holds for boarding and stops when
its collision sweep is blocked. The two pads at the far end let you push 12 kg
and 38 kg props over different physical materials. Look at a nearby crate and
press F to compare two seconds of measured travel and peak speed under the same
in-game push. F6 resets the entire course.
F1 through F4 put the player at the stairs, ramp, boarding dock or crate pad.
The centre marker highlights a nearby unobstructed crate when F can push it.
Space jumps from a standing position. On landing, the first-person view dips
briefly in proportion to the impact speed. The cooked lab measures jump
height, verifies that airborne travel adds no steps and checks that the view
returns to its resting height.

The cooked lab check walks both lane routes, verifies based movement over
225 cm of carrier travel, holds the carrier at a temporary obstruction and
checks automatic resumption after removal. It also renders the course and
confirms the four movable props. Authored dimensions and surfaces are lab
settings. The lab is cooked only with the Windows Development package.
