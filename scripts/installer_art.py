"""Draw the Windows installer's images from IPR's icon (packaging/linux/fr.drive_photo.IPR.svg).

The icon's shapes are drawn again with Pillow, four times larger then reduced, so that the
installer needs no SVG renderer. The images are committed in packaging/windows/ifw; run this
script again (python scripts/installer_art.py) only when the icon or the colours change.
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'packaging/windows/ifw'
NAVY = (0x1d, 0x35, 0x57)
GOLD = (0xf1, 0xc2, 0x7d)
# IPR's default dark theme (config/ipr-ui.ini [theme]).
BACKGROUND = (0x20, 0x24, 0x2b)
PANEL = (0x2a, 0x30, 0x39)
TEXT = (0xed, 0xf2, 0xf8)
SCALE = 4


def icon(size):
    """The icon of the SVG (a 64 unit square), at size pixels."""
    big = size * SCALE
    unit = big / 64
    image = Image.new('RGBA', (big, big), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    draw.rounded_rectangle((0, 0, big - 1, big - 1), radius=14 * unit, fill=NAVY)
    draw.ellipse(((32 - 21.5) * unit, (32 - 21.5) * unit, (32 + 21.5) * unit, (32 + 21.5) * unit), fill=GOLD)
    draw.ellipse(((32 - 16.5) * unit, (32 - 16.5) * unit, (32 + 16.5) * unit, (32 + 16.5) * unit), fill=NAVY)
    for points, opacity in (([(32, 13), (40, 27), (24, 27)], 0.95), ([(49, 38), (34, 41), (41, 28)], 0.75),
                            ([(17, 38), (25, 26), (31, 41)], 0.55)):
        blade = Image.new('RGBA', image.size, (0, 0, 0, 0))
        ImageDraw.Draw(blade).polygon([(x * unit, y * unit) for x, y in points], fill=GOLD + (round(255 * opacity),))
        image = Image.alpha_composite(image, blade)
    ImageDraw.Draw(image).ellipse(((32 - 6) * unit, (32 - 6) * unit, (32 + 6) * unit, (32 + 6) * unit), fill=NAVY)
    return image.resize((size, size), Image.LANCZOS)


def font(size, bold=False):
    for name in (('segoeuib.ttf', 'arialbd.ttf') if bold else ('segoeui.ttf', 'arial.ttf')):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            continue
    return ImageFont.load_default()


def banner(width, height):
    """The header of the Modern wizard: the theme's background, a gold rule, the icon on the right."""
    image = Image.new('RGBA', (width, height), BACKGROUND + (255,))
    draw = ImageDraw.Draw(image)
    for x in range(width):
        # From the panel colour on the left to the background on the right.
        t = x / (width - 1)
        draw.line([(x, 0), (x, height - 3)], fill=tuple(round(p + (b - p) * t) for p, b in zip(PANEL, BACKGROUND)))
    draw.rectangle((0, height - 2, width, height), fill=GOLD)
    mark = icon(height - 24)
    image.alpha_composite(mark, (width - mark.width - 16, 11))
    return image


def page_list(width):
    """Above the page list: the icon and the name."""
    image = Image.new('RGBA', (width, 132), (0, 0, 0, 0))
    mark = icon(72)
    image.alpha_composite(mark, ((width - mark.width) // 2, 8))
    draw = ImageDraw.Draw(image)
    title = font(22, bold=True)
    box = draw.textbbox((0, 0), 'IPR', font=title)
    draw.text(((width - (box[2] - box[0])) // 2, 88), 'IPR', font=title, fill=GOLD)
    return image


def main():
    sizes = [16, 24, 32, 48, 64, 128, 256]
    icon(256).save(OUT / 'ipr.ico', sizes=[(s, s) for s in sizes])
    icon(64).save(OUT / 'window.png')
    banner(820, 72).save(OUT / 'banner.png')
    page_list(170).save(OUT / 'pagelist.png')


if __name__ == '__main__':
    main()
