"""Original procedural Saturn console silhouette and badge, no vendor assets."""
from PIL import Image, ImageDraw, ImageFont
import sys


def logo():
    im = Image.new("RGBA", (920, 180))
    d = ImageDraw.Draw(im)
    d.ellipse((18, 30, 138, 150), outline="white", width=12)
    d.arc((0, 60, 160, 120), 155, 340, fill="white", width=10)
    d.text((178, 90), "SATURN", anchor="lm", fill="white",
           font=ImageFont.truetype("DejaVuSans-Bold.ttf", 124))
    return im.crop(im.getbbox())


def hardware():
    im = Image.new("RGBA", (820, 440))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((40, 45, 780, 400), radius=52, fill="#30343b", outline="#777f8c", width=5)
    d.ellipse((244, 62, 642, 356), fill="#414955", outline="#929bad", width=5)
    d.text((440, 210), "SATURN", anchor="mm", fill="#c3d6f1",
           font=ImageFont.truetype("DejaVuSans-Bold.ttf", 47))
    for x in (100, 704):
        d.ellipse((x-20, 200, x+20, 240), fill="#617899", outline="#a4b8d5", width=3)
    for x in (136, 520):
        d.rounded_rectangle((x, 358, x+150, 382), radius=8, fill="#171c24")
    return im.crop(im.getbbox())


if __name__ == "__main__":
    logo().save(sys.argv[1])
