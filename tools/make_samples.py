#!/usr/bin/env python3
"""Build the demo STL files: a hollow box with a known wall, a too-thin box
and a solid block. Binary STL, millimetres, no dependency."""

import math
import os
import struct

FACES = [
    (0, 2, 1), (0, 3, 2), (4, 5, 6), (4, 6, 7),
    (0, 1, 5), (0, 5, 4), (1, 2, 6), (1, 6, 5),
    (2, 3, 7), (2, 7, 6), (3, 0, 4), (3, 4, 7),
]


def box(x, y, z, s, inward=False):
    v = [(x, y, z), (x + s, y, z), (x + s, y + s, z), (x, y + s, z),
         (x, y, z + s), (x + s, y, z + s), (x + s, y + s, z + s), (x, y + s, z + s)]
    tris = [[v[a], v[b], v[c]] for a, b, c in FACES]
    if inward:
        tris = [[t[0], t[2], t[1]] for t in tris]
    return tris


def hollow(outer, wall):
    inner = outer - 2 * wall
    return box(0, 0, 0, outer) + box(wall, wall, wall, inner, inward=True)


def normal(t):
    a, b, c = t
    u = [b[i] - a[i] for i in range(3)]
    v = [c[i] - a[i] for i in range(3)]
    n = [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]]
    length = math.sqrt(sum(c * c for c in n))
    return [c / length for c in n] if length else [0, 0, 0]


def write(path, tris):
    with open(path, 'wb') as f:
        f.write(b'Wall Check sample'.ljust(80, b' '))
        f.write(struct.pack('<I', len(tris)))
        for t in tris:
            f.write(struct.pack('<3f', *normal(t)))
            for v in t:
                f.write(struct.pack('<3f', *v))
            f.write(b'\0\0')
    print(path, len(tris), 'triangles')


here = os.path.dirname(os.path.abspath(__file__))
out = os.path.join(here, '..', 'docs')
os.makedirs(out, exist_ok=True)
write(os.path.join(out, 'sample-wall-1mm.stl'), hollow(20, 1.0))
write(os.path.join(out, 'sample-wall-0.4mm.stl'), hollow(20, 0.4))
write(os.path.join(out, 'sample-solid-20mm.stl'), box(0, 0, 0, 20))
