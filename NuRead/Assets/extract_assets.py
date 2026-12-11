#!/usr/bin/env python3
"""NuRead face assets EXTRACTED FROM THE APPROVED ARTWORK (Victor).
Same method as NuDelay/NuShine: finish metalwork is cropped from the
approved stills themselves; live elements stay code-drawn.
  live: face--nuread-v1.png        (1920x1280, strong read)
  idle: face--nuread-v1--idle.png  (1920x1280, same geometry)
This face has NO knobs — none are extracted and none are invented.
Assets:
  screw.png    top-left corner screw head, centre (77,67), r=19 —
               the head itself is only ~38 px across in the still
               (measured from the corner zooms); the previous r=26
               crop was mostly dark panel around a tiny head, which
               is why it rendered as a silver speck on a black disc.
               Tight crop now: the silver head fills the asset.
  face_bg.png  brushed black metal: clean patch from the header band
               right of the title (x 1150..1800, y 128..205 — clear of
               the title, the state pill and the hero panels). The old
               360x80 patch mirror-tiled 4x8 read as rippled wood with
               visible seams. Now the patch is stretched ONCE over the
               full 2048x1280 (no tiling, no seams, no repeats) and
               its contrast is compressed toward its own mean so the
               brushing reads as subtle horizontal streaks only.
  panel_tex.png hero-panel black bevel strip x 300..700, y 180..204.
"""
from PIL import Image, ImageDraw, ImageFilter
SRC = "/home/hatch/workspace/your_files/pro-tools-plugin/new-faces-design/"
OUT = __file__.rsplit("/", 1)[0] + "/"
live = Image.open(SRC + "face--nuread-v1.png").convert("RGB")
assert live.size == (1920, 1280)
def save(img, name):
    img.save(OUT + name); print(name, img.size)
def circle_crop(img, cx, cy, r, pad=2):
    S = (r + pad) * 2
    crop = img.crop((cx - r - pad, cy - r - pad, cx + r + pad, cy + r + pad)).convert("RGBA")
    mask = Image.new("L", (S, S), 0)
    d = ImageDraw.Draw(mask)
    d.ellipse([pad, pad, pad + 2 * r, pad + 2 * r], fill=255)
    mask = mask.filter(ImageFilter.GaussianBlur(1.2))
    crop.putalpha(mask)
    return crop
save(circle_crop(live, 77, 67, 19), "screw.png")
def face_bg(img):
    # Brushed metal is a ROW phenomenon: fine horizontal streaks, no
    # vertical features. Take the patch's per-row mean colour profile
    # (650x77 -> 1x77), smooth it hard vertically (77 -> 12 -> full
    # height, so no single patch row can band), stretch it across the
    # full canvas, compress its contrast toward the mean, and lay
    # back a whisper of fine per-row grain from the patch's own row
    # residuals. One stretch, no tiling: no seams, no repeats, no
    # wood grain — the patch's left-to-right glow gradient (which
    # read as vertical streaking in v1) is averaged out by the
    # row-mean step.
    import numpy as np
    patch = img.crop((1150, 128, 1800, 205))
    pa = np.asarray(patch).astype(np.float32)
    profile = pa.mean(axis=1)                      # (77, 3) row means
    prof_img = Image.fromarray(profile.reshape(-1, 1, 3).astype(np.uint8))
    smooth = prof_img.resize((1, 12), Image.BICUBIC).resize((1, 1280), Image.BICUBIC)
    a = np.asarray(smooth).astype(np.float32).reshape(1280, 3)
    mean = a.mean(axis=0)
    a = mean + (a - mean) * 0.45
    # Fine grain: the patch's row-to-row residual, tiled by smooth
    # interpolation at a much smaller amplitude — 1-2 px streaks.
    resid = profile - profile.mean(axis=0)
    r_img = Image.fromarray(np.clip(resid * 4 + 128, 0, 255).astype(np.uint8).reshape(-1, 1, 3))
    r_full = np.asarray(r_img.resize((1, 1280), Image.BICUBIC)).astype(np.float32).reshape(1280, 3)
    a = a + (r_full - 128.0) * 0.06
    # Fine 1 px brushing grain at native resolution (seeded, so the
    # asset is reproducible): +-2 luminance, row-constant.
    rng = np.random.default_rng(20261210)
    grain = rng.uniform(-2.0, 2.0, size=(1280, 1, 1)).astype(np.float32)
    a = a + grain.reshape(1280, 1).repeat(3, axis=1) * np.array([1.0, 1.0, 0.9], dtype=np.float32)
    full = np.repeat(a[:, None, :], 2048, axis=1)
    out = Image.fromarray(np.clip(full, 0, 255).astype(np.uint8))
    return out.convert("RGBA")
save(face_bg(live), "face_bg.png")
save(live.crop((300, 180, 700, 204)).convert("RGBA"), "panel_tex.png")
print("done")
