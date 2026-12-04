"""Original procedural console silhouette and text badge for PS1 menus."""
from PIL import Image, ImageDraw, ImageFont
import sys


def logo():
    im = Image.new("RGBA", (720, 180))
    ImageDraw.Draw(im).text((360, 90), "PS1", anchor="mm", fill="white",
                           font=ImageFont.truetype("DejaVuSans-Bold.ttf", 130))
    return im.crop(im.getbbox())


def hardware():
    im = Image.new("RGBA", (820, 440))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((40, 45, 780, 400), radius=42, fill="#b7bbc2", outline="#737983", width=5)
    d.ellipse((250, 76, 630, 350), fill="#cbd0d7", outline="#737983", width=5)
    d.text((440, 216), "PS1", anchor="mm", fill="#454d5b",
           font=ImageFont.truetype("DejaVuSans-Bold.ttf", 64))
    for y in range(116, 288, 15):
        d.line((87, y, 170, y), fill="#737983", width=5)
    d.ellipse((691, 116, 735, 160), fill="#949ba7", outline="#636b78", width=3)
    d.ellipse((691, 252, 735, 296), fill="#949ba7", outline="#636b78", width=3)
    for x in (132, 294):
        d.rounded_rectangle((x, 355, x+122, 382), radius=8, fill="#525a67")
    return im.crop(im.getbbox())


if __name__ == "__main__":
    logo().save(sys.argv[1])
