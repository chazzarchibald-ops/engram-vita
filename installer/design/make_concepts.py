# Draws the 2.0 concepts for the Engram Installer's art: for each, the bubble
# (icon0.png, 128 x 128), the LiveArea background (840 x 500) and start gate
# (280 x 158), a mock-up of the page on the Vita, and a sheet with all of it.
# They show what Engram 2.0 does: Fluid's smoke, the lock screen's music
# player (coverflow, visualizer, Music Pulse), the scroll animations, and the
# lot fanned out like the Fan animation.
#
#   python make_concepts.py     writes out/concepts/<design>/{bg,startup,icon,mockup,bare,sheet}.png
# Shares its drawing and the mock-up with make_mockups.py.
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import numpy as np
from PIL import Image, ImageDraw, ImageFilter
from scipy.ndimage import map_coordinates

import make_mockups as mm
from make_mockups import ACCENT, BG_H, BG_W, DIM, GATE_H, GATE_W, TEXT, body, finish, glow, gradient, image, orb, text, title

OUT = os.path.join(mm.OUT, 'concepts')
ICON = 128
TAGLINE = ('Home screen and lock screen', 'tweaks for the PS Vita')
PALETTES = {
    'rainbow': [(255, 70, 140), (255, 160, 60), (80, 220, 170), (70, 150, 255), (170, 90, 255)],
    'ocean': [(40, 120, 255), (40, 210, 220), (120, 90, 255), (60, 230, 170)],
}
COVERS = [((255, 94, 120), (255, 190, 90)), ((70, 120, 255), (140, 230, 255)), ((150, 70, 255), (255, 110, 200)),
          ((30, 190, 160), (190, 255, 140)), ((255, 140, 60), (255, 70, 110))]


# ---- drawing ----

def scale_of():
    return mm.S


def fbm(x, y, lattices, base):
    """Fractal noise at (x, y) (in lattice cells at the base frequency), 0 to about 1."""
    total, amp, freq = np.zeros_like(x), 0.5, 1.0
    for lat in lattices:
        total += amp * map_coordinates(lat, [y * freq * base, x * freq * base], order=3, mode='wrap')
        amp *= 0.5
        freq *= 2.0
    return total


def smoke(w, h, seed, palette, shape, strength=1.0, zoom=1.0):
    """Coloured smoke, warped noise as Inigo Quilez's domain warping draws it.
    shape(x, y) in pixels gives how thick it is where (0 to 1)."""
    s = scale_of()
    rng = np.random.default_rng(seed)
    lattices = [rng.random((64, 64)) for _ in range(5)]
    y, x = np.mgrid[0:h * s, 0:w * s].astype(float)
    px, py = x / s, y / s
    u, v = px / (260.0 * zoom), py / (260.0 * zoom)
    lo = lattices[:3]  # the warps are smooth: only the low octaves
    q1, q2 = fbm(u, v, lo, 1.6), fbm(u + 5.2, v + 1.3, lo, 1.6)
    r1, r2 = fbm(u + 1.6 * q1 + 1.7, v + 1.6 * q2 + 9.2, lo, 1.6), fbm(u + 1.6 * q1 + 8.3, v + 1.6 * q2 + 2.8, lo, 1.6)
    d = fbm(u + 1.8 * r1, v + 1.8 * r2, lattices[:4], 1.6)
    d = (d - d.min()) / max(1e-6, d.max() - d.min())
    density = np.clip((d - 0.38) * 2.2, 0, 1) ** 1.5 * shape(px, py) * strength
    # the colour drifts through the palette with the warp
    t = (q1 * 1.7 + r2 * 1.3 + px / (w * 1.4)) % 1.0
    pal = np.array(palette + palette[:1], float)
    pos = t * (len(palette))
    i = np.floor(pos).astype(int) % len(palette)
    f = (pos - np.floor(pos))[:, :, None]
    colour = pal[i] * (1 - f) + pal[i + 1] * f
    # brighter where it's thickest, white at the very heart, as the sim draws it
    colour = colour * (0.55 + 0.9 * density[:, :, None]) + 255 * np.clip(density - 0.85, 0, 1)[:, :, None] * 0.9
    return colour, density


def add_smoke(arr, colour, density, alpha=1.0):
    a = np.clip(density * alpha, 0, 1)[:, :, None]
    arr[:] = arr * (1 - a) + colour * a + colour * a * 0.15


def rounded(img_size, box, radius):
    mask = Image.new('L', img_size, 0)
    ImageDraw.Draw(mask).rounded_rectangle(box, radius=radius, fill=255)
    return mask


def cover_image(w, h, c1, c2, seed):
    """A made-up album cover: a gradient with a couple of soft shapes. No real art."""
    s = scale_of()
    arr = gradient(w, h, c1, c2)
    rng = np.random.default_rng(seed)
    for _ in range(3):
        glow(arr, rng.random() * w, rng.random() * h, (0.25 + rng.random() * 0.3) * w,
             (255, 255, 255) if rng.random() < 0.5 else (20, 10, 40), 0.25)
    img = image(arr)
    d = ImageDraw.Draw(img)
    cx, cy = w * (0.3 + 0.4 * rng.random()), h * (0.3 + 0.4 * rng.random())
    r = w * 0.18
    d.ellipse([(cx - r) * s, (cy - r) * s, (cx + r) * s, (cy + r) * s], outline=(255, 255, 255), width=max(1, int(2 * s)))
    return img


def waves(arr, x0, x1, y_mid, amp, colours, strength=1.0, width=2.4, seed=0):
    """Siri-style waves: a few sine lines that swell in the middle and fade at the ends, glowing."""
    s = scale_of()
    h, w = arr.shape[:2]
    rng = np.random.default_rng(seed)
    y, x = np.mgrid[0:h, 0:w].astype(float)
    px, py = x / s, y / s
    inside = (px >= x0) & (px <= x1)
    t = np.clip((px - x0) / (x1 - x0), 0, 1)
    env = np.sin(np.pi * t) ** 2
    for k, col in enumerate(colours):
        f1, f2, ph = 2.2 + rng.random() * 2.0, 5 + rng.random() * 3, rng.random() * 6.28
        a = amp * (0.55 + 0.45 * rng.random())
        line = y_mid + a * env * (np.sin(t * f1 * 6.28 + ph) * 0.75 + np.sin(t * f2 * 6.28 + ph * 2) * 0.25)
        dist = np.abs(py - line)
        core = np.clip(1.0 - dist / width, 0, 1)
        halo = np.exp(-(dist / (width * 5)) ** 2) * 0.35
        fill = np.clip((line - py) * (py - y_mid) < 0, 0, 1) * 0  # (no fill)
        m = ((core + halo) * inside * (0.25 + 0.75 * env))[:, :, None]
        arr += m * np.array(col, float)[None, None, :] * strength


def bubble_row_cylinder(arr, cx, cy, radius, rows, cols, size, hues, spin=0.0, row_gap=70, alpha=1.0):
    """App bubbles wrapped round an upright cylinder, as Cylinder's scroll animation turns a page:
    small and dim round the sides, big and bright at the front."""
    items = []
    for r in range(rows):
        for c in range(cols):
            a = (c - (cols - 1) / 2) / cols * 2 * np.pi + spin
            z = np.cos(a)
            if z < -0.15:
                continue
            x = cx + radius * np.sin(a)
            y = cy + (r - (rows - 1) / 2) * row_gap * (0.78 + 0.22 * z)
            items.append((z, x, y, size * (0.55 + 0.45 * z), hues[(r * 3 + c) % len(hues)]))
    for z, x, y, rr, (edge, core) in sorted(items):
        orb(arr, x, y, rr, edge, core, alpha=alpha * (0.35 + 0.65 * max(0.0, z)))


HUES = [((20, 60, 235), (70, 190, 255)), ((92, 24, 228), (200, 130, 255)), ((200, 20, 140), (255, 138, 196)),
        ((0, 124, 160), (110, 246, 200)), ((30, 90, 230), (140, 210, 255)), ((210, 90, 20), (255, 196, 120))]


def wordmark(d, x, y, size=62, sub=True, tagline=True, colour=TEXT):
    text(d, x, y, 'Engram', title(size), colour)
    if sub:
        text(d, x + 4, y + size * 1.29, 'INSTALLER', body(14), ACCENT, spacing=5)
    if tagline:
        text(d, x + 4, y + size * 1.29 + 38, TAGLINE[0], body(15), DIM)
        text(d, x + 4, y + size * 1.29 + 60, TAGLINE[1], body(15), DIM)


FEATURES = ('Lock screen music player  ·  Visualizer  ·  Fluid  ·  Quick Menu covers',
            'Scroll and app page animations  ·  Motion Depth  ·  Loading animations  ·  Fonts')


def feature_lines(d, x, y, colour=(210, 214, 228)):
    text(d, x, y, FEATURES[0], body(12.5), colour, anchor='ma')
    text(d, x, y + 21, FEATURES[1], body(12.5), colour, anchor='ma')


def shadowed_text(img, items):
    """Text over something busy: a soft dark shadow under it first. items: (x, y, s, font, fill, anchor, spacing)."""
    s = scale_of()
    shadow = Image.new('L', img.size, 0)
    d = ImageDraw.Draw(shadow)
    for x, y, st, fnt, fill, anchor, spacing in items:
        text(d, x, y, st, fnt, 255, anchor=anchor, spacing=spacing)
    shadow = shadow.filter(ImageFilter.GaussianBlur(6 * s)).point(lambda v: min(255, int(v * 2.2)))
    dark = Image.new('RGB', img.size, (6, 8, 16))
    img.paste(dark, (0, 0), shadow.point(lambda v: int(v * 0.75)))
    d = ImageDraw.Draw(img)
    for x, y, st, fnt, fill, anchor, spacing in items:
        text(d, x, y, st, fnt, fill, anchor=anchor, spacing=spacing)


# ---- 1. Smoke: Fluid ----

def concept_smoke():
    arr = gradient(BG_W, BG_H, (8, 9, 16), (16, 18, 34))

    def shape(x, y):  # thick on the right and through the middle, clear behind the words
        return np.clip((x - 170) / 380.0, 0, 1) ** 1.2 * (0.55 + 0.45 * np.exp(-((y - 230) / 210.0) ** 2))

    colour, density = smoke(BG_W, BG_H, 7, PALETTES['rainbow'], shape, 1.15)
    add_smoke(arr, colour, density)
    img = image(arr)
    shadowed_text(img, [(34, 104, 'Engram', title(62), TEXT, 'la', 0),
                        (38, 184, 'INSTALLER', body(14), ACCENT, 'la', 5),
                        (38, 222, TAGLINE[0], body(15), DIM, 'la', 0),
                        (38, 244, TAGLINE[1], body(15), DIM, 'la', 0)])
    d = ImageDraw.Draw(img)
    feature_lines(d, 420, 438)
    bg = finish(img, BG_W, BG_H)

    arr = gradient(GATE_W, GATE_H, (8, 9, 16), (16, 18, 34))
    colour, density = smoke(GATE_W, GATE_H, 11, PALETTES['rainbow'], lambda x, y: np.ones_like(x), 1.1, zoom=0.45)
    add_smoke(arr, colour, density, 0.95)
    img = image(arr)
    shadowed_text(img, [(140, 24, 'Engram', title(44), (255, 255, 255), 'ma', 0),
                        (142, 84, 'INSTALLER', body(12), (220, 234, 255), 'ma', 6)])
    gate = finish(img, GATE_W, GATE_H)

    mm.S = 4
    arr = gradient(ICON, ICON, (8, 9, 16), (18, 20, 38))
    colour, density = smoke(ICON, ICON, 3, PALETTES['rainbow'], lambda x, y: np.ones_like(x), 1.25, zoom=0.22)
    add_smoke(arr, colour, density)
    img = image(arr)
    shadowed_text(img, [(65, 64, 'E', title(64), (255, 255, 255), 'mm', 0)])
    icon = finish(img, ICON, ICON)
    mm.S = 2
    return bg, gate, icon


# ---- 2. Lock Screen: the music player ----

def cover_card(w, h, c, seed, glow_px=0, glow_col=None):
    """A cover with rounded corners, and Music Pulse's glowing outline if glow_px."""
    s = scale_of()
    w, h = int(round(w)), int(round(h))
    pad = glow_px * 3
    out = Image.new('RGBA', ((w + pad * 2) * s, (h + pad * 2) * s), (0, 0, 0, 0))
    if glow_px:
        halo = Image.new('L', out.size, 0)
        ImageDraw.Draw(halo).rounded_rectangle([pad * s, pad * s, (pad + w) * s, (pad + h) * s], radius=14 * s,
                                               outline=255, width=glow_px * s)
        halo = halo.filter(ImageFilter.GaussianBlur(glow_px * 1.4 * s))
        layer = Image.new('RGBA', out.size, glow_col + (0,))
        layer.putalpha(halo.point(lambda v: min(255, int(v * 2.4))))
        out = Image.alpha_composite(out, layer)
    cov = cover_image(w, h, c[0], c[1], seed).convert('RGBA')
    mask = rounded(cov.size, [0, 0, cov.size[0] - 1, cov.size[1] - 1], 14 * s)
    out.paste(cov, (pad * s, pad * s), mask)
    if glow_px:
        ImageDraw.Draw(out).rounded_rectangle([pad * s, pad * s, (pad + w) * s, (pad + h) * s], radius=14 * s,
                                              outline=glow_col + (255,), width=max(1, int(1.5 * s)))
    return out, pad


def skew_card(card, squeeze, side):
    """A coverflow side card: turned away, its far edge shorter."""
    w, h = card.size
    near, far = (0, h), (int(h * squeeze * 0.5), int(h - h * squeeze * 0.5))
    if side < 0:  # turned left: the left edge is the far one
        quad = (0, far[0], 0, far[1], w, near[1], w, near[0])
    else:
        quad = (0, near[0], 0, near[1], w, far[1], w, far[0])
    return card.transform((w, h), Image.QUAD, quad, Image.BICUBIC)


def coverflow(img, cx, cy, size, colours, seeds, pulse=(255, 120, 190), spread=0.42):
    s = scale_of()
    size = int(round(size))
    order = [(-2, 0.42, 0.7), (2, 0.42, 0.7), (-1, 0.68, 0.84), (1, 0.68, 0.84)]
    for k, (pos, dim, sc) in enumerate(order):
        w = int(size * sc * 0.62)
        h = int(size * sc)
        card, _ = cover_card(w, h, colours[(pos + 2) % len(colours)], seeds[k])
        card = skew_card(card, 0.22 if abs(pos) == 1 else 0.3, -np.sign(pos))
        x = cx + pos * size * spread - w / 2
        y = cy - h / 2
        dark = Image.new('RGBA', card.size, (8, 10, 20, int(255 * (1 - dim))))
        dark.putalpha(Image.eval(card.getchannel('A'), lambda v: int(v * (1 - dim))))
        card = Image.alpha_composite(card, dark)
        img.paste(card, (int(x * s), int(y * s)), card)
    card, pad = cover_card(size, size, colours[2], seeds[-1], glow_px=6, glow_col=pulse)
    img.paste(card, (int((cx - size / 2 - pad) * s), int((cy - size / 2 - pad) * s)), card)


def concept_lockscreen():
    arr = gradient(BG_W, BG_H, (10, 10, 22), (22, 16, 40))
    glow(arr, 700, 200, 260, (255, 90, 160), 0.16)   # Color Flow: the cover's colours spill out
    glow(arr, 560, 430, 300, (120, 90, 255), 0.14)
    waves(arr, 0, 840, 392, 40, [(255, 90, 160), (120, 110, 255), (60, 220, 230)], 1.0, seed=4)
    img = image(arr)
    coverflow(img, 700, 205, 118, COVERS, [1, 2, 3, 4, 5], spread=0.48)
    d = ImageDraw.Draw(img)
    wordmark(d, 34, 92)
    text(d, 700, 282, 'Night Drive', body(14), TEXT, anchor='ma')
    text(d, 700, 302, 'Coverflow  ·  Music Pulse', body(11), DIM, anchor='ma')
    feature_lines(d, 420, 452)
    bg = finish(img, BG_W, BG_H)

    arr = gradient(GATE_W, GATE_H, (12, 10, 26), (30, 18, 48))
    glow(arr, 140, 60, 120, (255, 90, 160), 0.2)
    waves(arr, 0, 280, 118, 20, [(255, 90, 160), (120, 110, 255), (60, 220, 230)], 1.0, width=1.6, seed=9)
    img = image(arr)
    card, pad = cover_card(64, 64, COVERS[2], 5, glow_px=4, glow_col=(255, 120, 190))
    img.paste(card, (int((44 - pad) * 2), int((22 - pad) * 2)), card)
    d = ImageDraw.Draw(img)
    text(d, 126, 26, 'Engram', title(38), TEXT)
    text(d, 128, 72, 'INSTALLER', body(11), ACCENT, spacing=4)
    gate = finish(img, GATE_W, GATE_H)

    mm.S = 4
    arr = gradient(ICON, ICON, (14, 10, 30), (40, 20, 60))
    glow(arr, 64, 50, 70, (255, 90, 160), 0.3)
    waves(arr, 6, 122, 98, 13, [(255, 110, 180), (130, 120, 255), (70, 230, 240)], 1.2, width=1.5, seed=2)
    img = image(arr)
    card, pad = cover_card(56, 56, COVERS[2], 5, glow_px=3, glow_col=(255, 140, 200))
    img.paste(card, (int((36 - pad) * 4), int((16 - pad) * 4)), card)
    shadowed_text(img, [(64, 45, 'E', title(40), (255, 255, 255), 'mm', 0)])
    icon = finish(img, ICON, ICON)
    mm.S = 2
    return bg, gate, icon


# ---- 3. Cylinder: the scroll animations ----

def concept_cylinder():
    arr = gradient(BG_W, BG_H, (10, 12, 22), (24, 30, 58))
    glow(arr, 420, 200, 330, ACCENT, 0.08)
    bubble_row_cylinder(arr, 420, 190, 330, 4, 14, 30, HUES, spin=0.11, row_gap=78)
    x, y = grid_px(arr)
    shade = np.clip((y - 280) / 80.0, 0, 1) * 0.9
    arr[:] = arr * (1 - shade[:, :, None]) + np.array((14, 17, 30), float)[None, None, :] * shade[:, :, None]
    img = image(arr)
    d = ImageDraw.Draw(img)
    text(d, 34, 346, 'Engram', title(64), TEXT)
    text(d, 268, 384, 'INSTALLER', body(14), ACCENT, spacing=5)
    text(d, 806, 366, TAGLINE[0], body(15), DIM, anchor='ra')
    text(d, 806, 388, TAGLINE[1], body(15), DIM, anchor='ra')
    feature_lines(d, 420, 448, DIM)
    bg = finish(img, BG_W, BG_H)

    arr = gradient(GATE_W, GATE_H, (12, 14, 26), (28, 36, 70))
    bubble_row_cylinder(arr, 140, 79, 120, 2, 12, 15, HUES, spin=0.2, row_gap=40, alpha=0.75)
    img = image(arr)
    shadowed_text(img, [(140, 30, 'Engram', title(42), (255, 255, 255), 'ma', 0),
                        (142, 88, 'INSTALLER', body(12), (214, 232, 255), 'ma', 6)])
    gate = finish(img, GATE_W, GATE_H)

    mm.S = 4
    arr = gradient(ICON, ICON, (12, 14, 24), (30, 38, 74))
    glow(arr, 64, 64, 56, ACCENT, 0.2)
    bubble_row_cylinder(arr, 64, 64, 46, 3, 10, 11, HUES, spin=0.16, row_gap=30)
    img = image(arr)
    shadowed_text(img, [(65, 64, 'E', title(50), (255, 255, 255), 'mm', 0)])
    icon = finish(img, ICON, ICON)
    mm.S = 2
    return bg, gate, icon


def grid_px(arr):
    return mm.grid(arr)


# ---- 4. Fan: every feature on a card, fanned out ----

def card_base(w, h, top, bottom):
    s = scale_of()
    arr = gradient(w, h, top, bottom)
    return arr


def card_fonts(w, h):
    s = scale_of()
    arr = card_base(w, h, (40, 30, 90), (90, 40, 140))
    glow(arr, w * 0.3, h * 0.2, w, (255, 160, 220), 0.25)
    img = image(arr)
    d = ImageDraw.Draw(img)
    text(d, w / 2, h * 0.36, 'Aa', mm.font('Lobster-Regular.ttf', 52), (255, 255, 255), anchor='mm')
    text(d, w * 0.28, h * 0.62, 'Aa', mm.font('VT323-Regular.ttf', 30), (255, 220, 120), anchor='mm')
    text(d, w * 0.72, h * 0.62, 'Aa', mm.font('Pacifico-Regular.ttf', 24), (150, 230, 255), anchor='mm')
    return img, 'Fonts'


def card_visualizer(w, h):
    arr = card_base(w, h, (14, 12, 34), (40, 18, 60))
    s = scale_of()
    x0 = w * 0.15
    n = 9
    img = None
    # bars
    for i in range(n):
        bh = (0.25 + 0.7 * abs(np.sin(i * 1.7 + 0.6))) * h * 0.5
        x = x0 + i * (w - 2 * x0) / n
        glow(arr, x + 6, h * 0.72 - bh / 2, 22, (255, 90, 170) if i % 2 else (110, 120, 255), 0.0)
    img = image(arr)
    d = ImageDraw.Draw(img)
    for i in range(n):
        bh = (0.25 + 0.7 * abs(np.sin(i * 1.7 + 0.6))) * h * 0.5
        x = x0 + i * (w - 2 * x0) / n
        col = (255, 90, 170) if i % 3 == 0 else (120, 120, 255) if i % 3 == 1 else (70, 220, 230)
        d.rounded_rectangle([x * s, (h * 0.72 - bh) * s, (x + (w - 2 * x0) / n * 0.62) * s, h * 0.72 * s], radius=w * 0.03 * s,
                            fill=col)
    return img, 'Visualizer'


def card_fluid(w, h):
    arr = card_base(w, h, (8, 9, 16), (16, 18, 34))
    colour, density = smoke(w, h, 21, PALETTES['rainbow'], lambda x, y: np.ones_like(x), 1.5, zoom=0.14)
    add_smoke(arr, colour, density)
    return image(arr), 'Fluid'


def card_coverflow(w, h):
    arr = card_base(w, h, (20, 14, 40), (50, 22, 70))
    glow(arr, w / 2, h * 0.4, w * 0.6, (255, 90, 160), 0.2)
    img = image(arr)
    coverflow(img, w / 2, h * 0.42, w * 0.46, COVERS, [6, 7, 8, 9, 10], pulse=(255, 140, 200))
    return img, 'Coverflow'


def card_scroll(w, h):
    arr = card_base(w, h, (12, 16, 34), (26, 40, 86))
    bubble_row_cylinder(arr, w / 2, h * 0.42, w * 0.42, 3, 10, 12, HUES, spin=0.15, row_gap=34)
    return image(arr), 'Scroll Animations'


def card_logo(w, h):
    arr = card_base(w, h, (24, 26, 52), (50, 40, 110))
    glow(arr, w / 2, h * 0.45, w * 0.8, (120, 160, 255), 0.3)
    img = image(arr)
    d = ImageDraw.Draw(img)
    text(d, w / 2, h * 0.5, 'E', title(w * 0.78), (255, 255, 255), anchor='mm')
    return img, None


def feature_card(make, w, h, labels=True):
    s = scale_of()
    face, label = make(w, h)
    face = face.convert('RGBA')
    if labels and label:  # the label on a dark strip at the bottom
        strip = Image.new('RGBA', face.size, (0, 0, 0, 0))
        ImageDraw.Draw(strip).rectangle([0, int(h * 0.82 * s), face.size[0], face.size[1]], fill=(8, 10, 20, 170))
        face = Image.alpha_composite(face, strip)
        d = ImageDraw.Draw(face)
        text(d, w / 2, h * 0.91, label, body(min(12, w * 0.11)), (240, 240, 248), anchor='mm')
    radius = max(4, int(w * 0.11)) * s
    mask = rounded(face.size, [0, 0, face.size[0] - 1, face.size[1] - 1], radius)
    out = Image.new('RGBA', face.size, (0, 0, 0, 0))
    out.paste(face, (0, 0), mask)
    ImageDraw.Draw(out).rounded_rectangle([0, 0, face.size[0] - 1, face.size[1] - 1], radius=radius,
                                          outline=(255, 255, 255, 70), width=max(1, s))
    return out


def fan(img, pivot_x, pivot_y, makers, w, h, spread=13.0, reach=1.0, labels=True):
    """The cards turned about a point below them, like the Fan animation's blades."""
    s = scale_of()
    n = len(makers)
    cards = []
    for i, make in enumerate(makers):
        angle = (i - (n - 1) / 2) * spread
        cards.append((abs(i - (n - 1) / 2), angle, feature_card(make, w, h, labels)))
    for _, angle, card in sorted(cards, key=lambda c: -c[0]):
        # a soft shadow, then the card, each turned about the pivot
        big = Image.new('RGBA', img.size, (0, 0, 0, 0))
        cx, cy = pivot_x, pivot_y - h * reach
        x, y = int((cx - w / 2) * s), int((cy - h / 2) * s)
        shadow = Image.new('RGBA', card.size, (0, 0, 0, 0))
        shadow.putalpha(card.getchannel('A').point(lambda v: int(v * 0.55)))
        blur = max(2, w * 0.07)
        shadow = shadow.filter(ImageFilter.GaussianBlur(blur * s))
        big.paste(shadow, (x + int(blur * 0.5 * s), y + int(blur * s)), shadow)
        big.paste(card, (x, y), card)
        big = big.rotate(-angle, resample=Image.BICUBIC, center=(pivot_x * s, pivot_y * s))
        img.alpha_composite(big)


MAKERS = [card_fonts, card_visualizer, card_fluid, card_coverflow, card_scroll]


def concept_fan():
    arr = gradient(BG_W, BG_H, (10, 11, 22), (26, 26, 56))
    glow(arr, 640, 390, 260, (170, 96, 255), 0.18)
    glow(arr, 120, 470, 240, ACCENT, 0.08)
    img = image(arr).convert('RGBA')
    fan(img, 622, 748, MAKERS, 96, 138, spread=11.5, reach=2.71)
    img = img.convert('RGB')
    d = ImageDraw.Draw(img)
    wordmark(d, 34, 92)
    text(d, 38, 330, 'WHAT’S IN 2.1', body(11), ACCENT, spacing=3)
    lines = ['Sleep fixes: no more reboots or the Vita', 'turning itself off, on 3.60 and 3.65.',
             'Home screen fonts are trimmed, so they', 'take far less of its memory.']
    for k, line in enumerate(lines):
        text(d, 38, 352 + k * 20, line, body(13), DIM)
    # Every feature to date, top right: right of the Start gate (it ends at
    # x 568 here), below the page curl (to y 85) and above the cards (y 300).
    text(d, 586, 104, 'FEATURES', body(11), ACCENT, spacing=3)
    columns = [['Scroll Animations', 'Motion Depth', 'Icon Placement', 'App Page Animation',
                'Loading Animations', 'Fonts'],
               ['Music Player', 'Visualizer', 'Fluid', 'Color Flow', 'Music Pulse', 'Quick Menu Covers']]
    for c, items in enumerate(columns):
        for k, item in enumerate(items):
            text(d, 586 + c * 130, 126 + k * 19, item, body(11), DIM)
    bg = finish(img, BG_W, BG_H)

    arr = gradient(GATE_W, GATE_H, (12, 12, 26), (30, 30, 64))
    glow(arr, 222, 62, 90, (170, 96, 255), 0.22)
    img = image(arr).convert('RGBA')
    fan(img, 222, 260, [card_fonts, card_fluid, card_coverflow], 50, 72, spread=10, reach=2.75, labels=False)
    img = img.convert('RGB')
    d = ImageDraw.Draw(img)
    text(d, 16, 30, 'Engram', title(34), TEXT)
    text(d, 18, 76, 'INSTALLER', body(10.5), ACCENT, spacing=4)
    gate = finish(img, GATE_W, GATE_H)

    mm.S = 4
    arr = gradient(ICON, ICON, (16, 14, 34), (44, 34, 88))
    glow(arr, 64, 60, 60, (170, 96, 255), 0.25)
    img = image(arr).convert('RGBA')
    fan(img, 64, 238, [card_fluid, card_logo, card_coverflow], 50, 72, spread=12, reach=2.45, labels=False)
    icon = finish(img.convert('RGB'), ICON, ICON)
    mm.S = 2
    return bg, gate, icon


CONCEPTS = [('smoke', 'A. Smoke', 'Fluid’s smoke behind the name', concept_smoke),
            ('lockscreen', 'B. Lock Screen', 'Coverflow, visualizer and Music Pulse', concept_lockscreen),
            ('cylinder', 'C. Cylinder', 'App bubbles turning on a cylinder', concept_cylinder),
            ('fan', 'D. Fan', 'Every feature on a card, fanned out', concept_fan)]


# ---- the sheet: the mock-up, the bare page, the bubble and the gate ----

def bubble(icon, size):
    big = icon.resize((size * 4, size * 4), Image.LANCZOS)
    mask = Image.new('L', big.size, 0)
    ImageDraw.Draw(mask).ellipse([0, 0, big.size[0] - 1, big.size[1] - 1], fill=255)
    out = Image.new('RGBA', big.size, (0, 0, 0, 0))
    out.paste(big, (0, 0), mask)
    return out.resize((size, size), Image.LANCZOS)


def sheet(name, about, mock, gate, icon):
    from PIL import ImageFont
    W, H = 960, 544 + 250
    out = Image.new('RGB', (W, H), (18, 20, 32))
    out.paste(mock, (0, 0))
    d = ImageDraw.Draw(out)
    f_big = ImageFont.truetype(os.path.join(mm.FONTS, 'Righteous-Regular.ttf'), 34)
    f_small = ImageFont.truetype(os.path.join(mm.FONTS, 'Poppins-Regular.ttf'), 17)
    f_tiny = ImageFont.truetype(os.path.join(mm.FONTS, 'Poppins-Regular.ttf'), 13)
    d.text((32, 572), name, font=f_big, fill=(240, 240, 246))
    d.text((32, 620), about, font=f_small, fill=(170, 176, 196))
    # the bubble, as the home screen shows it, large and at its real size
    b = bubble(icon, 168)
    out.paste(b, (380, 586), b)
    d.text((380 + 84, 762), 'Icon', font=f_tiny, fill=(170, 176, 196), anchor='ma')
    b = bubble(icon, 88)
    out.paste(b, (570, 626), b)
    d.text((570 + 44, 762), 'Real size', font=f_tiny, fill=(170, 176, 196), anchor='ma')
    # the gate on its own
    out.paste(gate.convert('RGB'), (672, 590))
    d.text((672 + 140, 762), 'Start gate', font=f_tiny, fill=(170, 176, 196), anchor='ma')
    return out


def main():
    shot = Image.open(os.path.join(HERE, 'vita_screenshot.png')).convert('RGB')
    os.makedirs(OUT, exist_ok=True)
    sheets = []
    only = sys.argv[1:]
    for key, name, about, make in CONCEPTS:
        if only and key not in only:
            continue
        mm.S = 2
        bg, gate, icon = make()
        folder = os.path.join(OUT, key)
        os.makedirs(folder, exist_ok=True)
        bg.save(os.path.join(folder, 'bg.png'))
        gate.save(os.path.join(folder, 'startup.png'))
        icon.save(os.path.join(folder, 'icon0.png'))
        mock = mm.mockup(shot, bg, gate)
        mock.save(os.path.join(folder, 'mockup.png'))
        mm.bare(shot, bg).save(os.path.join(folder, 'bare.png'))
        sh = sheet(name, about, mock, gate, icon)
        sh.save(os.path.join(folder, 'sheet.png'))
        sheets.append(sh)
        print('drew', name)


if __name__ == '__main__':
    main()
