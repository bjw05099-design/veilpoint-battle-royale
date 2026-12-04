# Rolling contact workshop

Open `/Game/Maps/RollingLab` in Unreal 5.8 and play with one local player.
Press 1, 2 or 3 for the dry floor, smooth floor or grade. Aim at the handle.
F pushes the cart and T toggles the brake. F6 resets the carts and returns you
to the dry lane.

The 100 × 60 cm deck, 26 cm platform height, 20 × 5 cm wheels and 25 kg total
mass follow the published dimensions and net weight of a warehouse cart.
The workshop fixture uses fixed axle directions to compare rolling and braking
in straight lanes. The impulse, brake torque, rubber friction and two floor
values are gameplay settings without a measured stopping-distance reference.
[Kongamek KM731-4 specifications](https://kongamek.com/perfionproducts/plattformsvagnar/serie-700/serie-700---plattformsvagn-bygel/?variant=KM731-4)

Each wheel uses a separate Chaos body. The axle locks translation and the two
swing axes. Turning on the brake damps twist on the rear axles, so stopping
distance depends on the wheel-to-floor contact. The grade uses a 6.5% slope
with collision on the visible concrete.

For a Windows Development cook, include `/Game/Maps/RollingLab` in the map
list. Launch it by passing the map path to the packaged executable.
`scripts/test-native-rolling-lab.ps1` runs free rolling, dry and smooth
braking, and uphill contact at 30, 60 and 120 Hz. It reads wheel speed,
axle error, stopping distance and vertical displacement from the simulation.
