"""RJ12 jack fit-test plate: four variants of the measured jack, 1-4 dots mark each one.

Measured: body 12.2 wide x 15 deep, pegs 2.28 mm 11.72 apart and 5.96 behind the front face, pins 0.5 mm,
near pin row 8.25 behind the front face. Unsure: the row spacing and the zigzag, so the variants are
  1 dot: rows 2.0, stagger 1.02 (what the footprint uses)
  2 dots: rows 2.5, stagger 1.02
  3 dots: rows 2.0, stagger 1.27
  4 dots: rows 2.5, stagger 1.27
Seen from above (front edge towards you) the front pin row sits to the left of the back row.
The plate's front edge is the jack's front face: set the jack on the dotted side, its opening flush with that edge.
Regenerate: uvx --with numpy --from manifold3d python plate.py rj12-fit-test.stl
"""
import struct, sys
import numpy as np
from manifold3d import Manifold

T = 2.0                        # plate thickness
PIN_D, PEG_D = 1.2, 2.8        # a little oversized: printed holes come out small
PEG_X, PEG_BEHIND, NEAR_BEHIND = 11.72 / 2, 5.96, 8.25
VARIANTS = [(2.0, 1.02), (2.5, 1.02), (2.0, 1.27), (2.5, 1.27)]
BW, BD = 17.0, 15.0             # variant width, depth (front face to the jack's back)

def hole(x, y, d, depth=None, seg=48):
    h = T + 2 if depth is None else depth
    z = -1 if depth is None else T - depth
    return Manifold.cylinder(h, d / 2, d / 2, seg).translate([x, y, z])

plate = Manifold.cube([len(VARIANTS) * BW, BD, T])     # one strip: every variant's front face on the front edge (y 0)
for i, (row, stag) in enumerate(VARIANTS):
    cx = i * BW + BW / 2
    near = NEAR_BEHIND; far = near + row
    for n in range(1, 7):                              # seen from above: front row shifted left, back row right
        x = cx + (3.5 - n) * stag
        plate = plate - hole(x, far if n % 2 else near, PIN_D)
    for s in (-1, 1):
        plate = plate - hole(cx + s * PEG_X, PEG_BEHIND, PEG_D)
    for k in range(i + 1):                             # variant marks near the back edge
        plate = plate - hole(cx - i * 1.25 + k * 2.5, BD - 1.8, 1.2, depth=0.6, seg=24)
    if i:                                              # a groove between neighbouring variants
        plate = plate - Manifold.cube([0.6, BD + 2, 0.6]).translate([i * BW - 0.3, -1, T - 0.6])

m = plate.to_mesh()
v = np.asarray(m.vert_properties)[:, :3]; t = np.asarray(m.tri_verts)
with open(sys.argv[1], "wb") as f:
    f.write(b"rj12 fit test".ljust(80, b" ")); f.write(struct.pack("<I", len(t)))
    for a, b, c in t:
        p = v[[a, b, c]]; nrm = np.cross(p[1] - p[0], p[2] - p[0]); l = np.linalg.norm(nrm) or 1
        f.write(struct.pack("<12fH", *(nrm / l), *p.ravel(), 0))
print(f"{len(VARIANTS) * BW:.1f} x {BD:.1f} x {T} mm, {len(t)} triangles, volume {plate.volume():.0f} mm3, genus {plate.genus()}")
