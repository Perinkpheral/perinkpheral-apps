#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Build the offline lake layer from Natural Earth v5.1.2 GeoJSON. Requires Shapely 2."""
import hashlib
import json
import math
from pathlib import Path
import struct
import sys

from shapely.affinity import scale
from shapely.geometry import Polygon, shape

OUTPUT = Path(__file__).resolve().parents[1] / "files"


def features(path, digest):
    raw = Path(path).read_bytes()
    if hashlib.sha256(raw).hexdigest() != digest:
        raise ValueError(f"unexpected Natural Earth file: {path}")
    return [shape(f["geometry"]) for f in json.loads(raw)["features"]]


def encode_ring(points, west, south):
    # Small signed coordinate deltas use six bits. 63 is the escape for larger values.
    out = bytearray([len(points)])
    bits = used = 0

    def put(value, width):
        nonlocal bits, used
        bits |= value << used
        used += width
        while used >= 8:
            out.append(bits & 255)
            bits >>= 8
            used -= 8

    last = (west, south)
    for point in points:
        for current, previous in zip(point, last):
            delta = current - previous
            value = 2 * delta if delta >= 0 else -2 * delta - 1
            put(min(value, 63), 6)
            if value >= 63:
                put(min(value - 63, 255), 8)
            if value >= 318:
                put(value - 318, 16)
        last = point
    if used:
        out.append(bits)
    return out


def pack_lakes(lakes):
    index = bytearray()
    vertices = bytearray()
    for polygon in lakes:
        # Equalize horizontal and vertical distances locally before simplifying.
        cosine = math.cos(math.radians(polygon.centroid.y))
        local = scale(polygon, xfact=cosine, origin=(0, 0))
        simplified = local.simplify(2.2 / 111, preserve_topology=True)
        for hole, ring in enumerate([simplified.exterior, *simplified.interiors]):
            if Polygon(ring).area * 111**2 < 35:
                continue
            points = [(round(x / cosine * 100), round(y * 100)) for x, y in list(ring.coords)[:-1]]
            if len(points) > 160:
                raise ValueError("ring exceeds the device's point buffer")
            xs, ys = zip(*points)
            west, south = min(xs), min(ys)
            dx, dy = (max(xs) - west + 99) // 100, (max(ys) - south + 99) // 100
            index.extend(struct.pack("<hhBBH", west, south, dx, dy,
                                     len(vertices) | (0x8000 if hole else 0)))
            encoded = encode_ring(points, west, south)
            if len(encoded) > 256:
                raise ValueError("ring exceeds the device input buffer")
            vertices.extend(encoded)
    data = struct.pack("<H", len(index) // 8) + index + vertices
    if len(data) > 16384:
        raise ValueError("lake file exceeds the four blocks reserved for it")
    return data


if __name__ == "__main__":
    lakes = features(sys.argv[1], "d350b75978b26fe839b797c2c529b2fb8f47fb3983c03f4964e36d5df9378a52")
    (OUTPUT / "lakes.bin").write_bytes(pack_lakes(lakes))
