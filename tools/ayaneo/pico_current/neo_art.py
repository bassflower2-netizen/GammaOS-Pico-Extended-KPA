"""Original procedural Neo Geo console and wordmark for both menu packs."""
from PIL import Image, ImageDraw, ImageFont
import sys


def logo():
    im = Image.new("RGBA", (720, 180))
    d = ImageDraw.Draw(im)
    d.text((360, 90), "NEO GEO", anchor="mm", fill="white",
           font=ImageFont.truetype("DejaVuSans-Bold.ttf", 112))
    return im.crop(im.getbbox())


def hardware():
    im = Image.new("RGBA", (820, 440))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((40, 45, 780, 400), radius=42, fill="#25282e",
                        outline="#636b78", width=5)
    d.rounded_rectangle((155, 90, 665, 157), radius=12, fill="#090b10",
                        outline="#414956", width=4)
    for y in range(188, 280, 14):
        d.line((110, y, 710, y), fill="#10131a", width=5)
    d.text((410, 318), "NEO GEO", anchor="mm", fill="#e6c45f",
           font=ImageFont.truetype("DejaVuSans-Bold.ttf", 40))
    d.rounded_rectangle((110, 347, 203, 372), radius=7, fill="#0a0c10")
    d.rounded_rectangle((239, 347, 332, 372), radius=7, fill="#0a0c10")
    d.ellipse((680, 349, 698, 367), fill="#d65354")
    return im.crop(im.getbbox())


if __name__ == "__main__":
    logo().save(sys.argv[1])
