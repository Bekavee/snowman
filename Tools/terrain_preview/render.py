"""Preview renders of the terrain generator (heights.f32 / colors.f32 from dump.cpp).

python3 -I Tools/terrain_preview/render.py <dir> <N> <cell_m> <out_prefix>
Writes <out_prefix>_map.png (top down) and <out_prefix>_view*.png (perspective views).
"""
import sys
import numpy as np
from PIL import Image

d, n, cell, out = sys.argv[1], int(sys.argv[2]), float(sys.argv[3]), sys.argv[4]
H = np.fromfile(f"{d}/heights.f32", np.float32).reshape(n, n)
C = np.fromfile(f"{d}/colors.f32", np.float32).reshape(n, n, 3)
WATER = -40.0
half = (n - 1) * cell / 2

# Lighting (late afternoon sun), done in linear space.
gy, gx = np.gradient(H, cell)
nrm = np.dstack([-gx, -gy, np.ones_like(H)])
nrm /= np.linalg.norm(nrm, axis=2, keepdims=True)
sun = np.array([-0.70, -0.70, 0.19]); sun /= np.linalg.norm(sun)
lam = np.clip(nrm @ sun, 0, 1)[..., None]
sky = np.clip(nrm[..., 2:3] * 0.5 + 0.5, 0, 1)
lin = C ** 2.2
lit = lin * (lam * np.array([1.6, 1.0, 0.62]) + sky * np.array([0.16, 0.19, 0.27]))
# Water: depth tinted turquoise.
depth = np.clip(WATER - H, 0, None)[..., None]
water = np.where(depth > 0, 1.0, 0.0)
wcol = np.array([0.03, 0.30, 0.38]) * np.exp(-depth / 25.0) + np.array([0.01, 0.06, 0.16]) * (1 - np.exp(-depth / 25.0))
lit = lit * (1 - water) + (wcol + 0.08) * water
Hs = np.maximum(H, WATER)

def to_srgb(x):
    x = x / (1 + x * 0.25) * 1.25  # soft tonemap
    return (np.clip(x, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)

Image.fromarray(to_srgb(lit[::-1])).resize((900, 900), Image.LANCZOS).save(f"{out}_map.png")

def view(cx, cy, cz, yaw_deg, pitch, name, W=1280, Hh=720, fov=70, far=7000.0):
    yaw = np.radians(yaw_deg)
    img = np.zeros((Hh, W, 3))
    rows = np.arange(Hh)[:, None]
    # sky gradient
    t = rows / Hh
    skytop, skyhor = np.array([0.05, 0.08, 0.18]), np.array([0.70, 0.42, 0.25])
    img[:] = (skytop * (1 - t / 0.6).clip(0, 1) + skyhor * (t / 0.6).clip(0, 1))[:, None, :]
    haze = np.array([0.12, 0.15, 0.22])
    ybuf = np.full(W, Hh, dtype=np.int64)
    ang = yaw + np.radians(np.linspace(-fov / 2, fov / 2, W))
    dx, dy = np.cos(ang), np.sin(ang)
    focal = (W / 2) / np.tan(np.radians(fov / 2))
    corr = np.cos(ang - yaw)
    z = 2.0
    while z < far:
        px, py = cx + dx * z, cy + dy * z
        ix = np.clip(((px + half) / cell).astype(int), 0, n - 1)
        iy = np.clip(((py + half) / cell).astype(int), 0, n - 1)
        hz = Hs[iy, ix]
        zz = z * corr
        ys = (Hh / 2 - (hz - cz) / zz * focal + pitch).astype(np.int64)
        ys = np.clip(ys, 0, Hh)
        col = lit[iy, ix]
        fd = np.exp2(-np.clip(hz, 0, None) / 150.0)  # valley mist, thins with height
        f = (1 - np.exp(-z / 3000.0 * (0.25 + fd))) * 0.85
        col = col * (1 - f)[:, None] + haze * f[:, None]
        m = (rows >= ys[None, :]) & (rows < ybuf[None, :])
        if m.any():
            img = np.where(m[..., None], col[None, :, :], img)
        ybuf = np.minimum(ybuf, ys)
        z += 1.0 + z * 0.006
    Image.fromarray(to_srgb(img)).save(f"{out}_{name}.png")

def ground(x, y):
    return Hs[int((y + half) / cell), int((x + half) / cell)]

views = [
    (0, 0, 2.0, 30, 40, "view_spawn"),   # standing in the start meadow
    (-400, -300, 160.0, 45, 60, "view_rise"),
    (-1500, -1500, 650.0, 45, -120, "view_flyover"),
    (300, 0, 250.0, 120, -40, "view_peak_city"),
    (-900, -400, 60.0, 180, 20, "view_haunted"),
    (1200, -600, 80.0, -30, 20, "view_bright"),
]
for x, y, up, yaw, pitch, name in views:
    view(x, y, ground(x, y) + up, yaw, pitch, name)
print("ok")
