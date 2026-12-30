#!/usr/bin/env python3
"""Makes the macOS app icon from the app icon (#263).

  python3 -I packaging/macos/make-icon.py      writes packaging/macos/qsstv-experimental.iconset/, which the macOS
                                               workflow turns into the .icns with iconutil

A Mac icon is a rounded square of 824 px on a 1024 px canvas with a soft shadow below it. An icon with its own shape and edge
is shown as a small picture on a gray plate (macOS 26). The picture is the full square of packaging/android/make-launcher-icon.py.
Needs Pillow only.
"""
import importlib.util, os
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
OUT = os.path.join(HERE, "qsstv-experimental.iconset")
CANVAS, SHAPE, RADIUS = 1024, 824, 185          # Apple's icon grid
SHADOW_DOWN, SHADOW_BLUR, SHADOW_ALPHA = 12, 14, 77

def full_square():
    spec = importlib.util.spec_from_file_location("launcher", os.path.join(HERE, "..", "android", "make-launcher-icon.py"))
    launcher = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(launcher)
    return launcher.clean_square()

def mac_icon():
    edge = (CANVAS - SHAPE) // 2
    over = 4                                    # the shape is drawn larger and scaled down, for a smooth edge
    shape = Image.new("L", (SHAPE * over, SHAPE * over), 0)
    ImageDraw.Draw(shape).rounded_rectangle((0, 0, SHAPE * over - 1, SHAPE * over - 1), RADIUS * over, fill=255)
    shape = shape.resize((SHAPE, SHAPE), Image.LANCZOS)

    alpha = Image.new("L", (CANVAS, CANVAS), 0)
    alpha.paste(shape.point(lambda v: v * SHADOW_ALPHA // 255), (edge, edge + SHADOW_DOWN))
    icon = Image.new("RGBA", (CANVAS, CANVAS), (0, 0, 0, 0))
    icon.putalpha(alpha.filter(ImageFilter.GaussianBlur(SHADOW_BLUR)))

    picture = full_square().resize((SHAPE, SHAPE), Image.LANCZOS)
    picture.putalpha(shape)
    icon.alpha_composite(picture, (edge, edge))
    return icon

def main():
    icon = mac_icon()
    os.makedirs(OUT, exist_ok=True)
    for size in (16, 32, 128, 256, 512):
        for scale, suffix in ((1, ""), (2, "@2x")):
            icon.resize((size * scale, size * scale), Image.LANCZOS).save(
                os.path.join(OUT, f"icon_{size}x{size}{suffix}.png"), optimize=True)

if __name__ == "__main__":
    main()
