# Draws 2.0 app icon (icon0.png, 128 x 128) ideas for the Engram Installer to go
# with concept D (the Fan page), and a sheet that shows each as the home screen's
# bubble. (make_icons.py has the 1.x ideas.)
#
#   python make_icons_2.py [keys]   writes out/icons2/<key>.png and out/icons2/sheet.png
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

import make_concepts as mc
import make_mockups as mm
from make_mockups import finish, glow, gradient, image, orb, text, title

OUT = os.path.join(mm.OUT, 'icons2')
ICON = 128
S = 4
BG_TOP, BG_BOTTOM = (16, 14, 34), (44, 34, 88)  # concept D's colours
PURPLE = (170, 96, 255)
PINK, VIOLET, CYAN = (255, 96, 170), (150, 110, 255), (70, 220, 235)


def base(top=BG_TOP, bottom=BG_BOTTOM, glow_at=(64, 60), strength=0.25):
    arr = gradient(ICON, ICON, top, bottom)
    glow(arr, glow_at[0], glow_at[1], 60, PURPLE, strength)
    return arr


def mask_of(draw_fn):
    m = Image.new('L', (ICON * S, ICON * S), 0)
    draw_fn(ImageDraw.Draw(m))
    return m


def h_gradient(colours, w=ICON, h=ICON):
    """A left-to-right blend through colours, as an image."""
    t = np.linspace(0, 1, w * S)
    pos = t * (len(colours) - 1)
    i = np.minimum(np.floor(pos).astype(int), len(colours) - 2)
    f = (pos - i)[:, None]
    c = np.array(colours, float)
    row = c[i] * (1 - f) + c[i + 1] * f
    return Image.fromarray(np.repeat(row[None, :, :], h * S, axis=0).astype(np.uint8), 'RGB')


def glow_mask(img, mask, colour, radius, strength=1.0):
    """A coloured glow in the mask's shape, under what's drawn next."""
    blur = mask.filter(ImageFilter.GaussianBlur(radius * S)).point(lambda v: min(255, int(v * strength)))
    img.paste(Image.new('RGB', img.size, colour), (0, 0), blur)


def e_mask(size=96, x=64, y=64, fnt=None):
    fnt = fnt or title(size)
    return mask_of(lambda d: text(d, x, y, 'E', fnt, 255, anchor='mm'))


# ---- the ideas ----

def icon_fan_e():
    """Concept D's own: three cards fanned, the E card in front."""
    img = image(base()).convert('RGBA')
    mc.fan(img, 64, 238, [mc.card_fluid, mc.card_logo, mc.card_coverflow], 50, 72, spread=12, reach=2.45, labels=False)
    return img.convert('RGB')


def icon_fan_five():
    """All five feature cards fanned, no letter: the page's fan, small."""
    img = image(base(glow_at=(64, 70))).convert('RGBA')
    mc.fan(img, 64, 190, mc.MAKERS, 34, 50, spread=12, reach=2.5, labels=False)
    return img.convert('RGB')


def icon_eq_e():
    """An E whose arms are visualizer bars, each its own length, with peak marks."""
    img = image(base(strength=0.18))
    stem = (30, 26, 46, 102)
    arms = [(26, 42, 92), (56, 72, 76), (86, 102, 100)]  # top, bottom, right end
    peaks = [99, 83, 107]

    def shape(d):
        d.rounded_rectangle([v * S for v in stem], radius=3 * S, fill=255)
        for top, bottom, right in arms:
            d.rounded_rectangle([40 * S, top * S, right * S, bottom * S], radius=3 * S, fill=255)

    def caps(d):
        for (top, bottom, _), px in zip(arms, peaks):
            d.rounded_rectangle([px * S, top * S, (px + 4) * S, bottom * S], radius=2 * S, fill=255)

    m, c = mask_of(shape), mask_of(caps)
    glow_mask(img, m, (190, 90, 255), 9, 0.9)
    fill = h_gradient([PINK, VIOLET, CYAN])
    img.paste(fill, (0, 0), m)
    img.paste(fill, (0, 0), c.point(lambda v: int(v * 0.8)))
    return img


def icon_smoke_e():
    """Fluid's smoke inside a big E."""
    arr = base(top=(10, 10, 22), bottom=(30, 22, 60), strength=0.12)
    colour, density = mc.smoke(ICON, ICON, 5, mc.PALETTES['rainbow'], lambda x, y: np.ones_like(x), 1.8, zoom=0.16)
    faint = arr.copy()
    mc.add_smoke(faint, colour, density, 0.07)  # a little of it outside the letter
    inside = arr * 0.3 + np.array((60, 40, 110), float)
    mc.add_smoke(inside, colour, np.clip(density * 1.3 + 0.15, 0, 1))
    img = image(faint)
    m = e_mask(108, 65, 66)
    glow_mask(img, m, PURPLE, 7, 1.1)
    img.paste(image(inside), (0, 0), m)
    edge = m.filter(ImageFilter.FIND_EDGES).filter(ImageFilter.GaussianBlur(0.6 * S))
    img.paste((255, 255, 255), (0, 0), edge.point(lambda v: min(255, int(v * 1.6))))
    return img


def icon_coverflow_e():
    """Coverflow: covers turned away on both sides, the E card in front with Music Pulse's glow."""
    img = image(base(glow_at=(64, 58), strength=0.3)).convert('RGBA')
    for pos, c, seed in ((-1, mc.COVERS[0], 3), (1, mc.COVERS[1], 4)):
        card, _ = mc.cover_card(40, 58, c, seed)
        card = mc.skew_card(card, 0.24, -pos)
        dark = Image.new('RGBA', card.size, (8, 10, 20, 0))
        dark.putalpha(card.getchannel('A').point(lambda v: int(v * 0.35)))
        card = Image.alpha_composite(card, dark)
        x = 64 + pos * 40 - 20
        img.alpha_composite(card, (int(x * S), int((56 - 29) * S)))
    box = [33 * S, 20 * S, 95 * S, 92 * S]
    halo = Image.new('L', img.size, 0)
    ImageDraw.Draw(halo).rounded_rectangle(box, radius=7 * S, outline=255, width=3 * S)
    halo = halo.filter(ImageFilter.GaussianBlur(4 * S))
    layer = Image.new('RGBA', img.size, (255, 120, 200, 0))
    layer.putalpha(halo.point(lambda v: min(255, int(v * 2.6))))
    img = Image.alpha_composite(img, layer)
    img.alpha_composite(mc.feature_card(mc.card_logo, 62, 72, labels=False), (box[0], box[1]))
    ImageDraw.Draw(img).rounded_rectangle(box, radius=7 * S, outline=(255, 170, 220, 255), width=int(1.2 * S))
    arr = np.asarray(img.convert('RGB')).astype(float)
    mc.waves(arr, 8, 120, 106, 7, [PINK, VIOLET, CYAN], 1.0, width=1.2, seed=3)
    return image(arr)


def orbit_points(n, rx, ry, tilt, spin):
    pts = []
    c, s = np.cos(tilt), np.sin(tilt)
    for k in range(n):
        a = spin + k * 2 * np.pi / n
        x, y = rx * np.cos(a), ry * np.sin(a)
        pts.append((64 + x * c - y * s, 64 + x * s + y * c, np.sin(a), k))
    return sorted(pts, key=lambda p: p[2])


def icon_orbit():
    """App bubbles going round the E, as Sphere and the scroll animations move them."""
    arr = base(strength=0.22)
    pts = orbit_points(8, 50, 17, -0.32, 0.4)
    ring = mask_of(lambda d: None)
    rd = ImageDraw.Draw(ring)
    c, s_ = np.cos(-0.32), np.sin(-0.32)
    a = np.linspace(0, 2 * np.pi, 200)
    path = [((64 + 50 * np.cos(t) * c - 17 * np.sin(t) * s_) * S, (64 + 50 * np.cos(t) * s_ + 17 * np.sin(t) * c) * S)
            for t in a]
    rd.line(path + [path[0]], fill=255, width=int(1.2 * S))
    tmp = image(arr)
    tmp.paste((190, 160, 255), (0, 0), ring.point(lambda v: int(v * 0.45)))
    arr = np.asarray(tmp).astype(float).copy()
    for x, y, z, k in pts:
        if z < 0:
            h = mc.HUES[k % len(mc.HUES)]
            orb(arr, x, y, 7 + 3 * (z + 1), h[0], h[1], alpha=0.55 + 0.3 * (z + 1))
    img = image(arr)
    mc.shadowed_text(img, [(64, 63, 'E', title(70), (255, 255, 255), 'mm', 0)])
    arr = np.asarray(img).astype(float).copy()
    for x, y, z, k in pts:
        if z >= 0:
            h = mc.HUES[k % len(mc.HUES)]
            orb(arr, x, y, 9 + 4 * z, h[0], h[1])
    return image(arr)


def icon_petals():
    """A fan of colour cards opening upward behind the E, like the Fan animation."""
    img = image(base(glow_at=(64, 80), strength=0.2)).convert('RGBA')
    cols = [(255, 80, 120), (255, 150, 70), (255, 210, 90), (90, 220, 160), (70, 170, 255), (130, 110, 255),
            (210, 90, 255)]

    def maker(c):
        def make(w, h):
            arr = gradient(w, h, tuple(min(255, v + 50) for v in c), tuple(int(v * 0.55) for v in c))
            glow(arr, w * 0.3, h * 0.15, w, (255, 255, 255), 0.18)
            return image(arr), None
        return make

    mc.fan(img, 64, 112, [maker(c) for c in cols], 26, 74, spread=19, reach=0.62, labels=False)
    img = img.convert('RGB')
    disc = Image.new('L', img.size, 0)
    ImageDraw.Draw(disc).ellipse([38 * S, 82 * S, 90 * S, 134 * S], fill=255)
    glow_mask(img, disc, (0, 0, 0), 3, 0.7)
    img.paste(Image.new('RGB', img.size, (24, 20, 50)), (0, 0), disc)
    mc.shadowed_text(img, [(64, 100, 'E', title(36), (255, 255, 255), 'mm', 0)])
    return img


def icon_fonts_e():
    """Three Es in three fonts, one behind another: Fonts."""
    img = image(base(strength=0.22))
    layers = [('Audiowide-Regular.ttf', 80, 42, 54, PINK),
              ('VT323-Regular.ttf', 108, 88, 56, CYAN),
              ('Righteous-Regular.ttf', 84, 64, 70, (255, 255, 255))]
    for k, (name, size, x, y, colour) in enumerate(layers):
        m = e_mask(x=x, y=y, fnt=mm.font(name, size))
        front = k == len(layers) - 1
        if front:
            glow_mask(img, m, (10, 8, 24), 3, 1.6)  # a dark rim so it stands off the others
        glow_mask(img, m, colour, 5, 0.5 if not front else 0.35)
        img.paste(colour, (0, 0), m)
    return img


# ---- the coverflow card with bubbles going round it ----

TINTS = [PINK, CYAN, (255, 170, 70), VIOLET, (90, 230, 160), (80, 150, 255), (255, 110, 110)]
ORBIT = dict(cx=64, cy=62, rx=56, ry=19, tilt=-0.3)


ORBIT_CY = [66]  # where the orbit's middle is; the wave design lifts it


def orbit_xy(a, cx=64, cy=None, rx=50, ry=25, tilt=-0.26):
    cy = ORBIT_CY[0] if cy is None else cy
    c, s = np.cos(tilt), np.sin(tilt)
    x, y = rx * np.cos(a), ry * np.sin(a)
    return cx + x * c - y * s, cy + x * s + y * c


def local(arr, cx, cy, r):
    """The square of arr round (cx, cy), with its pixel grid in icon units, to draw a bubble in."""
    x0, y0 = max(0, int((cx - r) * S)), max(0, int((cy - r) * S))
    x1, y1 = min(arr.shape[1], int((cx + r) * S) + 1), min(arr.shape[0], int((cy + r) * S) + 1)
    yy, xx = np.mgrid[y0:y1, x0:x1]
    return arr[y0:y1, x0:x1], xx / S, yy / S


def glass_bubble(arr, cx, cy, r, tint, phase=0.0):
    """A soap-bubble of glass: clear in the middle, a rainbow sheen and a bright rim round
    the edge, a sharp highlight at the top left and a soft one at the bottom right."""
    glow(arr, cx, cy, r * 1.9, tint, 0.22)
    sub, x, y = local(arr, cx, cy, r + 1)
    dx, dy = (x - cx) / r, (y - cy) / r
    d2 = dx * dx + dy * dy
    inside = np.clip((1.0 - np.sqrt(d2)) * r * 1.5, 0, 1)[:, :, None]
    nz = np.sqrt(np.clip(1.0 - d2, 0, 1))
    fres = ((1.0 - nz) ** 2.2)[:, :, None]
    ang = np.arctan2(dy, dx) * 1.5 + phase
    irid = 0.5 + 0.5 * np.cos(ang[:, :, None] + np.array([0.0, 2.1, 4.2])[None, None, :])
    irid = irid * 0.55 + np.array(tint, float)[None, None, :] / 255 * 0.45
    core = np.exp(-d2 * 1.6)[:, :, None] * 0.35
    spec = np.exp(-((dx + 0.36) ** 2 + (dy + 0.40) ** 2) / 0.035)[:, :, None]
    spec2 = np.exp(-((dx - 0.42) ** 2 + (dy - 0.42) ** 2) / 0.03)[:, :, None] * 0.35
    body = sub * 0.55 + np.array(tint, float)[None, None, :] * (0.22 + core) + irid * 255 * fres * 1.2
    body += 255 * (spec + spec2)
    sub[:] = sub * (1 - inside) + body * inside


def neon_bubble(arr, cx, cy, r, tint, trail_from=None):
    """A glowing ball with a light trail behind it along the orbit."""
    if trail_from is not None:
        for k in range(22):
            a = trail_from - (k + 1) * 0.045
            tx, ty = orbit_xy(a)
            glow(arr, tx, ty, r * (0.8 - k * 0.025), tint, 0.5 * (1 - k / 22) ** 1.5)
    glow(arr, cx, cy, r * 2.6, tint, 0.35)
    glow(arr, cx, cy, r * 1.2, tint, 0.7)
    sub, x, y = local(arr, cx, cy, r + 1)
    d2 = ((x - cx) ** 2 + (y - cy) ** 2) / (r * r)
    inside = np.clip((1.0 - np.sqrt(d2)) * r * 1.5, 0, 1)[:, :, None]
    hot = np.exp(-d2 * 2.2)[:, :, None]
    body = np.array(tint, float)[None, None, :] * (1 - hot) + 255 * hot
    sub[:] = sub * (1 - inside) + body * inside


def gloss_bubble(arr, cx, cy, r, tint):
    """The home screen's own look: a glossy ball with a thin bright rim and a shadow."""
    glow(arr, cx + r * 0.25, cy + r * 0.55, r * 1.1, (0, 0, 0), -0.0)
    sub, x, y = local(arr, cx + 1, cy + 2, r + 3)
    d2 = ((x - cx - 0.8) ** 2 + (y - cy - 1.6) ** 2) / (r * r)
    sub[:] = sub * (1 - (np.exp(-d2 ** 2 * 1.2) * 0.55)[:, :, None])
    edge = tuple(int(v * 0.45) for v in tint)
    core = tuple(min(255, int(v * 0.6 + 110)) for v in tint)
    orb(arr, cx, cy, r, edge, core)
    mm.ring(arr, cx, cy, r - 0.5, 0.9, (255, 255, 255), 0.55)


def orbit_ring(arr, back, colour=(200, 170, 255), strength=0.5):
    """The orbit's path: the far half (back) or the near half."""
    m = Image.new('L', (arr.shape[1], arr.shape[0]), 0)
    d = ImageDraw.Draw(m)
    a = np.linspace(np.pi, 2 * np.pi, 120) if back else np.linspace(0, np.pi, 120)
    pts = [tuple(v * S for v in orbit_xy(t)) for t in a]
    d.line(pts, fill=255, width=int(1.0 * S))
    m = m.filter(ImageFilter.GaussianBlur(0.4 * S))
    k = (np.asarray(m).astype(float) / 255 * strength)[:, :, None]
    arr[:] = arr * (1 - k) + np.array(colour, float)[None, None, :] * k


def coverflow_card(img, covers=True, w=52, h=60, cy=58):
    """The E card with Music Pulse's glow, and covers turned away behind it."""
    cx = 64
    if covers:
        k = w / 52
        cw, ch = int(32 * k), int(46 * k)
        for pos, c, seed in ((-1, mc.COVERS[0], 3), (1, mc.COVERS[1], 4)):
            card, _ = mc.cover_card(cw, ch, c, seed)
            card = mc.skew_card(card, 0.24, -pos)
            dark = Image.new('RGBA', card.size, (8, 10, 20, 0))
            dark.putalpha(card.getchannel('A').point(lambda v: int(v * 0.4)))
            card = Image.alpha_composite(card, dark)
            img.alpha_composite(card, (int((cx + pos * 32 * k - cw / 2) * S), int((cy - ch / 2) * S)))
    box = [int((cx - w / 2) * S), int((cy - h / 2) * S), int((cx + w / 2) * S), int((cy + h / 2) * S)]
    halo = Image.new('L', img.size, 0)
    ImageDraw.Draw(halo).rounded_rectangle(box, radius=6 * S, outline=255, width=3 * S)
    halo = halo.filter(ImageFilter.GaussianBlur(4 * S))
    layer = Image.new('RGBA', img.size, (255, 120, 200, 0))
    layer.putalpha(halo.point(lambda v: min(255, int(v * 2.6))))
    img = Image.alpha_composite(img, layer)
    img.alpha_composite(mc.feature_card(mc.card_logo, w, h, labels=False), (box[0], box[1]))
    ImageDraw.Draw(img).rounded_rectangle(box, radius=6 * S, outline=(255, 170, 220, 255), width=int(1.1 * S))
    return img


def orbit_card(style, covers=True, n=6, spin=0.35, card=(52, 60), card_y=58, wave_y=None):
    """The coverflow card with bubbles going round it: the far ones behind it, the near ones in front."""
    arr = base(glow_at=(64, 60), strength=0.3)
    angles = [spin + k * 2 * np.pi / n for k in range(n)]
    items = sorted(((np.sin(a), a, k) for k, a in enumerate(angles)))

    def draw(z, a, k):
        x, y = orbit_xy(a)
        r = 7.0 + 5.5 * (z + 1) / 2
        tint = TINTS[k % len(TINTS)]
        if style == 'glass':
            glass_bubble(arr, x, y, r, tint, phase=k * 1.3)
        elif style == 'neon':
            neon_bubble(arr, x, y, r * 0.75, tint, trail_from=a)
        else:
            gloss_bubble(arr, x, y, r, tint)

    orbit_ring(arr, True)
    for z, a, k in items:
        if z < 0:
            draw(z, a, k)
    img = coverflow_card(image(arr).convert('RGBA'), covers, card[0], card[1], card_y)
    arr = np.asarray(img.convert('RGB')).astype(float).copy()
    if wave_y is not None:  # the visualizer's Siri wave, under the card
        mc.waves(arr, 10, 118, wave_y, 9, [PINK, VIOLET, CYAN], 1.1, width=1.3, seed=3)
    orbit_ring(arr, False, strength=0.6)
    for z, a, k in items:
        if z >= 0:
            draw(z, a, k)
    return image(arr)


def icon_orbit_glass():
    return orbit_card('glass')


def icon_orbit_neon():
    return orbit_card('neon')


def icon_orbit_gloss():
    return orbit_card('gloss')


def icon_orbit_glass_wave():
    ORBIT_CY[0] = 56
    try:
        return orbit_card('glass', card=(42, 48), card_y=52, wave_y=104)
    finally:
        ORBIT_CY[0] = 66


def icon_orbit_glass_solo():
    return orbit_card('glass', covers=False)


ICONS = [('fan_e', 'Fan, E card', 'As in concept D', icon_fan_e),
         ('fan_five', 'Five cards', 'The page’s fan, no letter', icon_fan_five),
         ('eq_e', 'Visualizer E', 'The E’s arms are bars', icon_eq_e),
         ('smoke_e', 'Smoke E', 'Fluid inside the letter', icon_smoke_e),
         ('coverflow_e', 'Coverflow E', 'Covers, Music Pulse, wave', icon_coverflow_e),
         ('orbit', 'Orbit', 'Bubbles circling the E', icon_orbit),
         ('petals', 'Petal fan', 'Colour cards opening', icon_petals),
         ('fonts_e', 'Font E', 'One E in three fonts', icon_fonts_e),
         ('orbit_glass', 'Glass orbit', 'Soap-bubble glass, coverflow', icon_orbit_glass),
         ('orbit_neon', 'Neon orbit', 'Glowing, with light trails', icon_orbit_neon),
         ('orbit_gloss', 'Gloss orbit', 'Glossy, rimmed like the home screen', icon_orbit_gloss),
         ('orbit_glass_wave', 'Glass orbit, wave', 'Smaller cards, wave under', icon_orbit_glass_wave),
         ('orbit_glass_solo', 'Glass, one card', 'Glass bubbles, no side covers', icon_orbit_glass_solo)]


def bubble(icon, size):
    big = icon.resize((size * 4, size * 4), Image.LANCZOS)
    mask = Image.new('L', big.size, 0)
    ImageDraw.Draw(mask).ellipse([0, 0, big.size[0] - 1, big.size[1] - 1], fill=255)
    out = Image.new('RGBA', big.size, (0, 0, 0, 0))
    out.paste(big, (0, 0), mask)
    return out.resize((size, size), Image.LANCZOS)


def sheet(icons):
    cols, cw, ch = 4, 240, 250
    W, H = cols * cw, 70 + ch * ((len(icons) + cols - 1) // cols)
    t = np.linspace(0, 1, H)[:, None, None]
    bg = np.array((20, 30, 70), float) * (1 - t) + np.array((10, 12, 30), float) * t  # like the home screen
    out = Image.fromarray(np.repeat(bg, W, axis=1).astype(np.uint8), 'RGB')
    d = ImageDraw.Draw(out)
    f = lambda n, s: ImageFont.truetype(os.path.join(mm.FONTS, n), s)
    d.text((24, 18), 'Engram Installer: icon ideas', font=f('Righteous-Regular.ttf', 28), fill=(240, 240, 246))
    for k, (key, name, about, img) in enumerate(icons):
        x0, y0 = (k % cols) * cw, 70 + (k // cols) * ch
        d.text((x0 + 18, y0 + 4), f'{k + 1}. {name}', font=f('Righteous-Regular.ttf', 19), fill=(236, 236, 240))
        d.text((x0 + 18, y0 + 30), about, font=f('Poppins-Regular.ttf', 13), fill=(170, 176, 196))
        b = bubble(img, 150)
        out.paste(b, (x0 + 14, y0 + 62), b)
        b = bubble(img, 60)  # about the size the home screen shows it
        out.paste(b, (x0 + 168, y0 + 150), b)
    return out


def main():
    os.makedirs(OUT, exist_ok=True)
    only = sys.argv[1:]
    done = []
    for key, name, about, make in ICONS:
        if only and key not in only:
            continue
        mm.S = S
        img = finish(make(), ICON, ICON)
        img.save(os.path.join(OUT, key + '.png'))
        done.append((key, name, about, img))
        print('drew', name)
    mm.S = 2
    sheet(done).save(os.path.join(OUT, 'sheet.png'))


if __name__ == '__main__':
    main()
