"""Draws the logo: a G made of the path of a planet that falls towards a star.

Needs Pillow. Writes assets/icon.ico, assets/logo.svg, assets/thumbnails/logo.png and the two pictures of the installer.
"""
import math
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
TOP, BOTTOM = (26, 36, 72), (7, 10, 20)          # background
COLD, WARM = (56, 120, 246), (125, 226, 255)     # the path, from its faint end to the planet
STAR = (255, 196, 84)


def path(width):
    """Centre line and half width of the stroke, on a square from -1 to 1 with y down."""
    points = []
    for i in range(241):
        t = i / 240
        angle = math.radians(-42 - 318 * t)      # from the upper right, over the top, round to 3 o'clock
        points.append((0.62 * math.cos(angle), 0.62 * math.sin(angle), width * (0.16 + 0.84 * t ** 0.8)))
    return points


def outline(points):
    left, right = [], []
    for i, (x, y, w) in enumerate(points):
        a, b = points[max(i - 1, 0)], points[min(i + 1, len(points) - 1)]
        dx, dy = b[0] - a[0], b[1] - a[1]
        length = math.hypot(dx, dy)
        left.append((x - w * dy / length, y + w * dx / length))
        right.append((x + w * dy / length, y - w * dx / length))
    return left + right[::-1]


def blend(a, b, t):
    return tuple(round(p + (q - p) * t) for p, q in zip(a, b))


def draw(size, tile=True):
    """Small icons get a bolder stroke, or it would vanish."""
    n = size * 8 if size <= 64 else size * 3
    bold = {16: 1.55, 20: 1.45, 24: 1.4, 32: 1.25, 48: 1.1}.get(size, 1.0)
    width, star = 0.105 * bold, 0.17 * (1 + 0.35 * (bold - 1))
    at = lambda x, y: ((x + 1) * n / 2, (y + 1) * n / 2)
    disc = lambda x, y, r: [*at(x - r, y - r), *at(x + r, y + r)]

    picture = Image.new("RGBA", (n, n))
    if tile:
        shade = Image.new("RGBA", (1, n))
        for y in range(n):
            shade.putpixel((0, y), (*blend(TOP, BOTTOM, y / n), 255))
        mask = Image.new("L", (n, n))
        ImageDraw.Draw(mask).rounded_rectangle([0, 0, n - 1, n - 1], radius=n * 0.22, fill=255)
        picture.paste(shade.resize((n, n)), mask=mask)
    if size >= 48:  # the star's light
        glow = Image.new("L", (n, n))
        ImageDraw.Draw(glow).ellipse(disc(0, 0, star * 1.25), fill=170)
        glow = glow.filter(ImageFilter.GaussianBlur(n * 0.055))
        light = Image.new("RGBA", (n, n), (*STAR, 0))
        light.putalpha(ImageChops.multiply(glow, picture.getchannel("A")) if tile else glow)
        picture = Image.alpha_composite(picture, light)

    pen = ImageDraw.Draw(picture)
    points = path(width)
    for i in range(len(points) - 1):
        color = blend(COLD, WARM, (i / (len(points) - 1)) ** 1.5)
        pen.polygon([at(*p) for p in outline(points[i:i + 2])], fill=(*color, 255))
        x, y, w = points[i + 1]
        pen.ellipse(disc(x, y, w), fill=(*color, 255))
    x, y, w = points[-1]
    pen.rounded_rectangle([*at(0.29 * bold ** 0.5, y - w), *at(x + w, y + w)], radius=w * n / 2, fill=(*WARM, 255))  # the bar of the G
    pen.ellipse(disc(0, 0, star), fill=(*STAR, 255))
    return picture.resize((size, size), Image.LANCZOS)


def svg():
    p = lambda v: f"{(v + 1) * 256:.1f}"
    points = path(0.105)
    x, y, w = points[-1]
    shape = "M" + "L".join(f"{p(a)} {p(b)}" for a, b in outline(points)) + "Z"
    hexa = lambda c: "#%02x%02x%02x" % c
    return f"""<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512" role="img" aria-label="Gravity Playground">
<defs>
<linearGradient id="sky" x2="0" y2="1"><stop stop-color="{hexa(TOP)}"/><stop offset="1" stop-color="{hexa(BOTTOM)}"/></linearGradient>
<linearGradient id="path" x1=".2" y1="0" x2=".8" y2="1"><stop stop-color="{hexa(COLD)}"/><stop offset="1" stop-color="{hexa(WARM)}"/></linearGradient>
<radialGradient id="light"><stop offset=".45" stop-color="{hexa(STAR)}" stop-opacity=".5"/><stop offset="1" stop-color="{hexa(STAR)}" stop-opacity="0"/></radialGradient>
</defs>
<rect width="512" height="512" rx="113" fill="url(#sky)"/>
<circle cx="256" cy="256" r="95" fill="url(#light)"/>
<path d="{shape}" fill="url(#path)"/>
<rect x="{p(0.29)}" y="{p(y - w)}" width="{(x + w - 0.29) * 256:.1f}" height="{2 * w * 256:.1f}" rx="{w * 256:.1f}" fill="{hexa(WARM)}"/>
<circle cx="256" cy="256" r="{0.17 * 256:.1f}" fill="{hexa(STAR)}"/>
</svg>
"""


def main():
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    icons = [draw(s) for s in sizes]
    icons[-1].save(ROOT / "assets/icon.ico", sizes=[(s, s) for s in sizes], append_images=icons[:-1])
    (ROOT / "assets/logo.svg").write_text(svg(), encoding="utf-8", newline="\n")
    draw(256).save(ROOT / "assets/thumbnails/logo.png", optimize=True)
    small = Image.new("RGB", (147, 147), (255, 255, 255))  # Inno Setup scales it down
    logo = draw(147)
    small.paste(logo, mask=logo)
    small.save(ROOT / "installer/logo-small.bmp")


if __name__ == "__main__":
    main()
