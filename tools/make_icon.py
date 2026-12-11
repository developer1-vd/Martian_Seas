#!/usr/bin/env python3
"""Draws the Martian Seas app icon and writes it in every format the platforms use.

    python3 tools/make_icon.py

Writes, in assets/icon/:
  martian_seas.png    512 x 512, the window icon the game sets at runtime (Windows, Linux)
  martian_seas.ico    Windows: built into the .exe (16 to 256 px)
  martian_seas.icns   macOS: the .app bundle's icon (16 to 1024 px)
  martian_seas_256.png  Linux: the launcher icon next to martian-seas.desktop

The picture matches the logo on the start screen: Mars with its blue seas and a
gold ring, on a starry night-blue tile. Needs Pillow and numpy.
"""
import io
import math
import os
import struct

import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "..", "assets", "icon")
N = 2048  # drawn at twice 1024, then scaled down: smooth edges


def smooth(e0, e1, x):
    t = np.clip((x - e0) / (e1 - e0), 0, 1)
    return t * t * (3 - 2 * t)


def over(dst, rgb, a):
    """Paint rgb (H x W x 3 or a colour) with coverage a (H x W) over dst."""
    a = a[..., None]
    dst[..., :3] = dst[..., :3] * (1 - a) + np.asarray(rgb, dtype=np.float64) * a
    dst[..., 3:4] = dst[..., 3:4] * (1 - a) + a


def noise(x, y, seed):
    """Cheap smooth value noise from a sum of rotated waves."""
    rng = np.random.default_rng(seed)
    v = np.zeros_like(x)
    amp = 1.0
    for octave in range(5):
        for _ in range(3):
            ang = rng.uniform(0, math.pi)
            ph = rng.uniform(0, 2 * math.pi)
            f = (1.6 * 2 ** octave) * rng.uniform(0.8, 1.2)
            v += amp * np.sin((x * math.cos(ang) + y * math.sin(ang)) * f + ph)
        amp *= 0.55
    return v / 4.0


def draw():
    yy, xx = np.mgrid[0:N, 0:N].astype(np.float64)
    u = (xx + 0.5) / N  # 0..1
    v = (yy + 0.5) / N
    img = np.zeros((N, N, 4))

    # --- the tile: a rounded square of night sky
    m = 0.07   # margin
    r = 0.2    # corner radius
    qx = np.abs(u - 0.5) - (0.5 - m - r)
    qy = np.abs(v - 0.5) - (0.5 - m - r)
    d = np.hypot(np.maximum(qx, 0), np.maximum(qy, 0)) + np.minimum(np.maximum(qx, qy), 0) - r
    tile = smooth(1.5 / N, -1.5 / N, d)
    dist = np.hypot(u - 0.42, v - 0.36)
    sky = np.stack([0.10 - dist * 0.07, 0.07 - dist * 0.04, 0.22 - dist * 0.16], -1)
    sky = np.clip(sky, 0.015, 1)
    neb = np.clip(noise(u * 3, v * 3, 7) * 0.5 + 0.2, 0, 1) * smooth(0.75, 0.2, dist)
    sky += neb[..., None] * np.array([0.10, 0.06, 0.20])
    over(img, sky, tile)
    rng = np.random.default_rng(11)
    for _ in range(90):  # stars
        sx, sy = rng.uniform(m + 0.03, 1 - m - 0.03, 2)
        if math.hypot(sx - 0.5, sy - 0.53) < 0.36:
            continue
        rad = rng.uniform(0.6, 2.2) / 1024
        b = rng.uniform(0.5, 1.0)
        star = smooth(rad * 1.6, rad * 0.4, np.hypot(u - sx, v - sy)) * tile
        over(img, (b, b, min(1.0, b + 0.1)), star)

    # --- the ring: its far half, which the planet hides
    cx, cy, pr = 0.5, 0.535, 0.285
    tilt = math.radians(-17)
    lx = (u - cx) * math.cos(tilt) + (v - cy) * math.sin(tilt)
    ly = -(u - cx) * math.sin(tilt) + (v - cy) * math.cos(tilt)
    ell = np.hypot(lx / 0.43, ly / 0.105)
    ringA = smooth(0.055, 0.025, np.abs(ell - 1.0)) * tile
    ringCol = np.stack([0.95 + 0 * u, 0.74 + 0.1 * np.cos(lx * 30), 0.30 + 0 * u], -1)
    ringShade = (0.75 + 0.25 * smooth(-0.4, 0.4, lx))[..., None]
    back = ly < 0
    over(img, ringCol * ringShade, ringA * back)

    # --- Mars
    px, py = (u - cx) / pr, (v - cy) / pr
    rr = np.hypot(px, py)
    disk = smooth(1.0 + 1.5 / (N * pr), 1.0 - 1.5 / (N * pr), rr)
    pz = np.sqrt(np.clip(1 - px * px - py * py, 0, 1))
    light = np.array([-0.55, -0.6, 0.58])
    light /= np.linalg.norm(light)
    lam = np.clip(px * light[0] + py * light[1] + pz * light[2], 0, 1)
    # surface: rusty orange with darker lands, a polar cap and blue seas
    sx, sy = px * 1.6, py * 1.6
    land = noise(sx + 3, sy, 3)
    base = np.stack([0.86 + 0 * px, 0.40 + 0 * px, 0.18 + 0 * px], -1)
    darker = np.array([0.55, 0.22, 0.12])
    k = smooth(0.05, 0.35, land)[..., None]
    surf = base * (1 - k) + darker * k
    seas = smooth(-0.18, -0.30, noise(sx - 2, sy + 1, 21) - 0.35 * py)  # more water low down
    seaCol = np.array([0.20, 0.58, 1.0]) * (0.8 + 0.2 * noise(sx * 3, sy * 3, 5)[..., None])
    surf = surf * (1 - seas[..., None]) + seaCol * seas[..., None]
    cap = smooth(-0.70, -0.82, py + 0.06 * noise(sx * 2, sy * 2, 9))
    surf = surf * (1 - cap[..., None]) + np.array([0.97, 0.96, 0.95]) * cap[..., None]
    shade = (0.24 + 0.85 * lam ** 0.8)[..., None]
    spec = (np.clip(px * -0.4 + py * -0.45 + pz * 0.8, 0, 1) ** 40 * 0.5 * seas)[..., None]
    rim = (smooth(0.75, 1.0, rr) * 0.35)[..., None] * np.array([1.0, 0.55, 0.35])
    planet = np.clip(surf * shade + spec + rim * (0.4 + lam[..., None]), 0, 1)
    over(img, planet, disk * tile)
    glow = smooth(1.12, 1.0, rr) * (1 - disk) * 0.35 * tile
    over(img, (1.0, 0.5, 0.3), glow)

    # --- the ring's near half, over the planet
    front = ly >= 0
    over(img, ringCol * ringShade, ringA * front)

    rgba = (np.clip(img, 0, 1) * 255 + 0.5).astype(np.uint8)
    return Image.fromarray(rgba, "RGBA").resize((1024, 1024), Image.LANCZOS)


def png_bytes(im):
    b = io.BytesIO()
    im.save(b, "PNG", optimize=True)
    return b.getvalue()


def write_icns(big, path):
    # Each entry: 4-byte type, 4-byte length (including this 8-byte header), PNG data.
    kinds = [("icp4", 16), ("icp5", 32), ("icp6", 64), ("ic07", 128), ("ic08", 256), ("ic09", 512), ("ic10", 1024),
             ("ic11", 32), ("ic12", 64), ("ic13", 256), ("ic14", 512)]
    body = b""
    for kind, size in kinds:
        data = png_bytes(big.resize((size, size), Image.LANCZOS))
        body += kind.encode() + struct.pack(">I", len(data) + 8) + data
    with open(path, "wb") as f:
        f.write(b"icns" + struct.pack(">I", len(body) + 8) + body)


def main():
    os.makedirs(OUT, exist_ok=True)
    big = draw()
    big.resize((512, 512), Image.LANCZOS).save(os.path.join(OUT, "martian_seas.png"), optimize=True)
    big.resize((256, 256), Image.LANCZOS).save(os.path.join(OUT, "martian_seas_256.png"), optimize=True)
    big.save(os.path.join(OUT, "martian_seas.ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    write_icns(big, os.path.join(OUT, "martian_seas.icns"))
    print("wrote", OUT)


if __name__ == "__main__":
    main()
