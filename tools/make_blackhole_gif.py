"""Generate blackhole/blackhole.gif: a looping animated black hole."""
import math
from pathlib import Path

import numpy as np
from PIL import Image

SIZE = 320
FRAMES = 40
OUT = Path(__file__).resolve().parent.parent / "blackhole" / "blackhole.gif"

rng = np.random.default_rng(7)
y, x = np.mgrid[0:SIZE, 0:SIZE].astype(np.float32)
cx = cy = SIZE / 2
dx, dy = x - cx, (y - cy) * 2.6          # squash vertically: tilted disk
r = np.hypot(dx, dy)
theta = np.arctan2(dy, dx)
rr = np.hypot(x - cx, y - cy)            # true radius for the shadow/halo

# Static starfield
stars = np.zeros((SIZE, SIZE), np.float32)
idx = rng.integers(0, SIZE, size=(220, 2))
stars[idx[:, 0], idx[:, 1]] = rng.uniform(0.3, 1.0, 220)

horizon = 46
disk_in, disk_out = 58, 150

frames = []
for f in range(FRAMES):
    phase = 2 * math.pi * f / FRAMES
    # Swirling streaks: spiral arms that rotate one full turn per loop
    swirl = 0.5 + 0.5 * np.sin(6 * theta - 0.08 * r + 3 * phase)
    swirl = swirl ** 3
    radial = np.clip((r - disk_in) / 12, 0, 1) * np.clip((disk_out - r) / 60, 0, 1)
    disk = radial * (0.35 + 0.65 * swirl) * (1.4 - r / disk_out)
    # Doppler beaming: one side brighter
    disk *= 0.6 + 0.4 * np.cos(theta + math.pi)

    # Photon ring + lensed glow around the shadow
    ring = np.exp(-((rr - horizon - 4) ** 2) / 10) * (0.8 + 0.2 * math.sin(phase * 2))
    halo = np.exp(-((rr - horizon) ** 2) / 900) * 0.35

    intensity = np.clip(disk + ring + halo, 0, 1.6)
    rch = np.clip(intensity * 255 * 1.0, 0, 255)
    gch = np.clip(intensity * 255 * 0.62, 0, 255)
    bch = np.clip(intensity * 255 * 0.25 + stars * 200, 0, 255)
    rch = np.maximum(rch, stars * 220)
    gch = np.maximum(gch, stars * 220)

    img = np.stack([rch, gch, bch], axis=-1)
    img[rr < horizon] = 0                 # event horizon shadow

    frames.append(Image.fromarray(img.astype(np.uint8)).convert("P", palette=Image.ADAPTIVE, colors=128))

OUT.parent.mkdir(parents=True, exist_ok=True)
frames[0].save(OUT, save_all=True, append_images=frames[1:], duration=50, loop=0, optimize=True)
print(f"wrote {OUT} ({OUT.stat().st_size // 1024} KB)")
