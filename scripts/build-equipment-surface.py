"""Generate one tile of original metal and molded-polymer surface variation."""

import runpy
from pathlib import Path


NAME = "T_VPEquipmentSurface"
SIZE = 256


def create(output):
    generator = runpy.run_path(str(Path(__file__).with_name("build-aden-ground-detail.py")))
    field = generator["field"]
    metal = field(78391, ((8, .40), (32, .26), (64, .22), (128, .12)))
    polymer = field(14449, ((32, .18), (64, .50), (128, .32)))
    sheen = field(99187, ((8, .56), (16, .28), (64, .16)))
    rows = []
    for y in range(SIZE):
        row = bytearray()
        for i in range(y * SIZE, (y + 1) * SIZE):
            # R is fine metal variation, G is molded grain, and B varies broad sheen.
            row.extend(round(255 * (.5 + .5 * channel[i])) for channel in (metal, polymer, sheen))
        rows.append(row)
    output.mkdir(parents=True, exist_ok=True)
    path = output / f"{NAME}.png"
    path.write_bytes(generator["png"](rows, 2))
    return path
