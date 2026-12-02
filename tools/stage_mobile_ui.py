"""Generate the mobile presentation assets from a locally installed Fallout 1.

Runtime artwork and fonts are derived offline from the player's master.dat.
Neutral frames and button surfaces are drawn to fit the existing mobile layout.
Nothing is written to the installation. Generated files belong under artifacts/.
"""

import argparse
import os
import shutil
import struct
import tempfile
from functools import lru_cache
from pathlib import Path

from game_asset_formats import Archive, fonts, frames, palette


ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "artifacts" / "mobile-ui-assets"
INK = (31, 29, 19)
BRASS = (231, 208, 140)
GREEN = (112, 219, 90)
DARK = (12, 22, 15)
FIELD = (26, 38, 31)
EDGE = (109, 119, 87)


def rgba(color):
    return bytes((*color, 255)) if len(color) == 3 else bytes(color)


class Bitmap:
    """A small offline raster surface with SDL-compatible BMP output."""

    def __init__(self, width, height, color=(0, 0, 0, 0)):
        self.width = width
        self.height = height
        self.pixels = bytearray(rgba(color) * width * height)

    def rect(self, box, color):
        x, y, w, h = box
        if x < 0 or y < 0 or x + w > self.width or y + h > self.height:
            raise ValueError(f"Rectangle {box} outside {self.width}x{self.height}")
        row = rgba(color) * w
        for offset_y in range(y, y + h):
            start = (offset_y * self.width + x) * 4
            self.pixels[start:start + len(row)] = row

    def border(self, box, color, thick=2):
        x, y, w, h = box
        self.rect((x, y, w, thick), color)
        self.rect((x, y + h - thick, w, thick), color)
        self.rect((x, y, thick, h), color)
        self.rect((x + w - thick, y, thick, h), color)

    def gradient(self, box, top, bottom):
        x, y, w, h = box
        for i in range(h):
            tone = tuple(a + (b - a) * i // max(1, h - 1) for a, b in zip(top, bottom))
            self.rect((x, y + i, w, 1), tone)

    def fit(self, image, box):
        x, y, w, h = box
        scale = min(w / image.width, h / image.height)
        width = max(1, round(scale * image.width))
        height = max(1, round(scale * image.height))
        x += (w - width) // 2
        y += (h - height) // 2
        step_x = [int(j * image.width / width) * 4 for j in range(width)]
        for dy in range(height):
            source_row = int(dy * image.height / height) * image.width * 4
            target = ((y + dy) * self.width + x) * 4
            for dx in step_x:
                start = source_row + dx
                if image.pixels[start + 3]:
                    self.pixels[target:target + 4] = image.pixels[start:start + 4]
                target += 4

    def save(self, path):
        # BITMAPV4HEADER with an explicit alpha mask keeps transparent art intact.
        path.parent.mkdir(parents=True, exist_ok=True)
        width, height = self.width, self.height
        pixels = bytearray(len(self.pixels))
        stride = width * 4
        for y in range(height):
            src = self.pixels[(height - y - 1) * stride:(height - y) * stride]
            start = y * stride
            pixels[start:start + stride:4] = src[2::4]
            pixels[start + 1:start + stride:4] = src[1::4]
            pixels[start + 2:start + stride:4] = src[0::4]
            pixels[start + 3:start + stride:4] = src[3::4]
        header = struct.pack("<IiiHHIIiiII", 108, width, height, 1, 32, 3, len(pixels), 2835, 2835, 0, 0)
        header += struct.pack("<IIIII", 0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000, 0x73524742)
        header += bytes(48)
        with path.open("wb") as file:
            file.write(struct.pack("<2sIHHI", b"BM", 122 + len(pixels), 0, 0, 122))
            file.write(header)
            file.write(pixels)


def glyph_width(font, char, height):
    glyph = font["glyphs"][ord(char)]
    width = font["word_spacing"] if char == " " else glyph["width"] + font["letter_spacing"]
    return max(1, round(width * height / font["height"]))


def glyph_draw(surface, font, char, x, y, height, color):
    glyph = font["glyphs"][ord(char)]
    source_w, source_h = glyph["width"], glyph["height"]
    if not source_w or not source_h:
        return
    scale = height / font["height"]
    w, h = max(1, round(source_w * scale)), max(1, round(source_h * scale))
    y += round(glyph["offset_y"] * scale)
    for dy in range(h):
        sy = dy * source_h // h
        for dx in range(w):
            sx = dx * source_w // w
            coverage = glyph["pixels"][sy * source_w + sx]
            if coverage >= 2 and 0 <= x + dx < surface.width and 0 <= y + dy < surface.height:
                surface.rect((x + dx, y + dy, 1, 1), color)


def text(surface, font, label, box, size, color=BRASS, align="center"):
    x, y, w, h = box
    while size > 1 and sum(glyph_width(font, c, size) for c in label) > w:
        size -= 1
    width = sum(glyph_width(font, c, size) for c in label)
    if align == "center":
        x += (w - width) // 2
    y += (h - size) // 2
    for c in label:
        glyph_draw(surface, font, c, x, y, size, color)
        x += glyph_width(font, c, size)


def font_atlas(out, name, font):
    surface = Bitmap(1024, 384, (0, 0, 0))
    for i in range(95):
        glyph_draw(surface, font, chr(32 + i), i % 16 * 64 + 2, i // 16 * 64 + 2, 32, (255, 255, 255))
    surface.save(out / f"{name}.bmp")
    advances = [str(glyph_width(font, chr(i), 32)) for i in range(32, 127)]
    (out / f"{name}-widths.txt").write_text(" ".join(advances) + "\n", encoding="ascii")


class Generator:
    def __init__(self, archive, out):
        self.archive = archive
        self.out = out
        self.colors = palette(archive.read("color.pal"))
        self.body = fonts(archive.read("font0.aaf"), "aaf")
        self.heading = fonts(archive.read("font4.aaf"), "aaf")
        self.skill_art = [line.partition(";")[0].strip().lower() for line in
                          archive.read("art/skilldex/skilldex.lst").decode("ascii").splitlines()]

    def write(self, name, bitmap):
        bitmap.save(self.out / f"{name}.bmp")

    @lru_cache(maxsize=256)
    def art(self, path, style="color", transparent=True):
        frame = frames(self.archive.read(path))["directions"][0]["frames"][0]
        image = Bitmap(frame["width"], frame["height"])
        if style == "color":
            colors = [rgba(c) for c in self.colors]
            if transparent:
                colors[0] = bytes(4)
        else:
            # Skilldex cards already contain artwork on paper. Extract the dark
            # strokes so the original illustrations fit the mobile cards.
            shade = {"green": GREEN, "ink": INK, "selected": (18, 36, 20)}[style]
            colors = [rgba(shade) if sum(color) < 110 else bytes(4) for color in self.colors]
            colors[0] = bytes(4)
        image.pixels = bytearray(b"".join(colors[index] for index in frame["pixels"]))
        return image

    def skilldex(self, index, style):
        return self.art("art/skilldex/" + self.skill_art[index], style)

    def panel(self, surface, box):
        surface.rect(box, FIELD)
        surface.border(box, EDGE)

    def button(self, name, title, size):
        w, h = size
        for state, top, bottom, fg in (
            ("normal", (68, 80, 61), (36, 48, 38), BRASS),
            ("pressed", (28, 50, 35), (45, 76, 49), GREEN),
            ("disabled", (45, 50, 43), (31, 37, 32), (142, 146, 121)),
        ):
            bmp = Bitmap(w, h)
            bmp.gradient((0, 0, w, h), top, bottom)
            bmp.border((0, 0, w, h), EDGE)
            text(bmp, self.heading, title, (8, 0, w - 16, h), min(36, h - 8), fg)
            self.write(f"{name}-{state}", bmp)

    def start(self):
        bmp = Bitmap(1278, 590, (14, 21, 16))
        self.panel(bmp, (18, 35, 895, 520))
        menu = self.art("art/intrface/mainmenu.frm", transparent=False)
        # Keep the illustration left of the original baked-in menu controls.
        width = menu.width * 3 // 5
        illustration = Bitmap(width, menu.height)
        for y in range(menu.height):
            source = y * menu.width * 4
            target = y * width * 4
            illustration.pixels[target:target + width * 4] = menu.pixels[source:source + width * 4]
        bmp.fit(illustration, (22, 39, 887, 512))
        self.panel(bmp, (941, 22, 300, 367))
        text(bmp, self.heading, "FALLOUT MOBILE", (943, 24, 296, 28), 24)
        self.write("menu-chassis", bmp)
        for index, title in enumerate(("INTRO", "NEW GAME", "LOAD GAME", "SETTINGS", "CREDITS", "EXIT")):
            self.button(f"menu-{index}", title, (235, 42))

        bmp = Bitmap(1278, 590, (14, 21, 16))
        self.panel(bmp, (43, 43, 1016, 445))
        self.panel(bmp, (60, 95, 343, 335))
        self.panel(bmp, (415, 95, 300, 335))
        self.panel(bmp, (728, 95, 315, 335))
        self.panel(bmp, (1093, 58, 179, 524))
        text(bmp, self.heading, "SELECT CHARACTER", (43, 2, 1016, 36), 27)
        self.write("select-chassis", bmp)
        for name, title in (("modify", "MODIFY"), ("create", "CREATE"), ("select-back", "BACK"), ("take", "TAKE")):
            self.button(name, title, (161, 77))

    def shared_surfaces(self):
        self.write("m02/metal-tile", Bitmap(123, 90, (48, 60, 49)))
        frame = Bitmap(32, 32)
        frame.border((0, 0, 32, 32), EDGE, 2)
        self.write("m02/panel-frame", frame)
        for state, face in (("on", (45, 76, 49)), ("off", (53, 66, 54))):
            plate = Bitmap(16, 16)
            plate.border((0, 0, 16, 16), BRASS if state == "on" else EDGE)
            self.write(f"m02/plate-{state}", plate)
            self.write(f"m02/plate-{state}-tile", Bitmap(123, 20, face))
        paper = Bitmap(160, 101)
        paper.gradient((0, 0, 160, 101), (225, 204, 153), (199, 176, 123))
        self.write("m02/paper", paper)

    def create_chassis(self):
        bmp = Bitmap(1278, 590, (15, 24, 17))
        for box in ((8, 48, 262, 325), (283, 48, 171, 104), (283, 157, 171, 216),
                    (475, 221, 322, 151), (8, 377, 790, 209), (817, 3, 456, 508)):
            self.panel(bmp, box)
        for i, name in enumerate(("ST", "PE", "EN", "CH", "IN", "AG", "LK")):
            text(bmp, self.heading, name, (16, 52 + round(i * 45.08), 55, 37), 27)
        text(bmp, self.heading, "POINTS", (290, 50, 125, 32), 29)
        text(bmp, self.heading, "DERIVED STATS", (285, 159, 165, 24), 19)
        text(bmp, self.heading, "TRAITS", (26, 378, 130, 25), 23)
        text(bmp, self.heading, "TAG SKILLS", (832, 9, 370, 38), 30)
        self.write("m02/create-chassis", bmp)
        for name, label, size in (
            ("plus-0", "+", (39, 43)), ("minus-0", "-", (35, 43)),
            ("options", "OPTIONS", (147, 62)), ("done", "DONE", (149, 62)), ("cancel", "CANCEL", (149, 62)),
        ):
            self.button(f"m02/create-{name}", label, size)
        for name in ("maleoff", "maleon", "femoff", "femon"):
            self.write(f"m02/{name}", self.art(f"art/intrface/{name}.frm"))

    def cards(self):
        groups = {"stats": range(7), "skills": range(28, 46), "traits": range(55, 71)}
        for group, art_ids in groups.items():
            for index, art_id in enumerate(art_ids):
                self.write(f"m02/detail-{group}-{index}", self.skilldex(art_id, "ink"))
                if group == "stats":
                    continue
                name = "tags" if group == "skills" else group
                for selected in (False, True):
                    # The last two skill cards stretch across two columns.
                    height = 91 if (group == "skills" and index >= 16) else 86
                    width = 180 if (group == "skills" and index >= 16) else 89
                    card = Bitmap(width, height, (98, 156, 81) if selected else DARK)
                    card.border((0, 0, width, height), BRASS if selected else EDGE)
                    card.fit(self.skilldex(art_id, "selected" if selected else "green"),
                             (4, 4, width - 8, height - (25 if group == "skills" else 8)))
                    if group == "skills":
                        card.rect((5, height - 23, width - 10, 20), DARK)
                    self.write(f"m02/{name}-{index}-{'on' if selected else 'off'}", card)

    def record(self):
        bmp = Bitmap(1278, 590, (15, 24, 17))
        for box in ((8, 7, 799, 47), (10, 61, 255, 299), (273, 61, 189, 299),
                    (474, 269, 330, 91), (8, 370, 799, 210), (816, 3, 456, 510)):
            self.panel(bmp, box)
        text(bmp, self.heading, "SKILLS", (832, 8, 286, 47), 27)
        self.write("m03/record-chassis", bmp)
        for name, ident in (
            ("ac", 18), ("ap", 75), ("carry", 20), ("melee", 32), ("damage", 22),
            ("poison", 23), ("radiation", 83), ("sequence", 24), ("healing", 25), ("critical", 26),
            ("perks", 71), ("karma", 47), ("kills", 46),
        ):
            self.write(f"m03/detail-{name}", self.skilldex(ident, "ink"))
        for index in range(64):
            art_id = 72 + index if 72 + index < len(self.skill_art) and self.skill_art[72 + index] else 71
            self.write(f"m03/perk-{index}", self.skilldex(art_id, "green"))
            self.write(f"m03/perk-detail-{index}", self.skilldex(art_id, "ink"))

    def hud(self):
        for name, w, h, top, bottom, border in (
            ("chassis", 288, 590, (52, 63, 52), (27, 40, 32), EDGE),
            ("console", 530, 86, (44, 59, 47), (24, 35, 28), EDGE),
            ("monitor", 278, 130, (19, 34, 23), (9, 17, 12), EDGE),
            ("weapon", 265, 104, (41, 53, 44), (25, 36, 29), BRASS),
        ):
            bmp = Bitmap(w, h)
            bmp.gradient((0, 0, w, h), top, bottom)
            bmp.border((0, 0, w, h), border, 3)
            self.write(f"m04/{name}", bmp)
        for asset in ("bigredup", "bigreddn", "endanim", "hlgrn", "hlred", "hlyel"):
            self.write(f"m04/world-{asset}", self.art(f"art/intrface/{asset}.frm"))

    def dialogue_and_clock(self):
        bmp = Bitmap(1278, 308, (25, 39, 30))
        self.panel(bmp, (9, 6, 293, 213))
        self.panel(bmp, (978, 6, 291, 213))
        text(bmp, self.heading, "DIALOGUE", (17, 15, 277, 37), 27)
        self.write("next/dialogue-wings", bmp)
        self.write("next/speech", Bitmap(396, 60, DARK))
        self.write("next/world-pipx", self.art("art/intrface/pipx.frm"))
        bmp = Bitmap(145, 185, (216, 203, 153))
        bmp.border((2, 2, 141, 181), EDGE)
        text(bmp, self.heading, "VAULT 13", (8, 10, 129, 42), 21, INK)
        self.write("next/note", bmp)
        for digit in "0123456789":
            bmp = Bitmap(28, 40, DARK)
            bmp.border((0, 0, 28, 40), EDGE)
            text(bmp, self.heading, digit, (1, 0, 26, 40), 29, BRASS)
            self.write(f"next/clock-digit-{digit}", bmp)

    def generate(self):
        font_atlas(self.out, "font", self.body)
        font_atlas(self.out, "m02/heading", self.heading)
        self.start()
        self.shared_surfaces()
        self.create_chassis()
        self.cards()
        self.record()
        self.hud()
        self.dialogue_and_clock()


def apply_export(generated, export):
    export = export.resolve(strict=True)
    if (export / "mobile-ui").is_dir():
        export = export / "mobile-ui"
    for target in generated.rglob("*"):
        if not target.is_file():
            continue
        source = export / target.relative_to(generated)
        if not source.is_file():
            continue
        if source.stat().st_size > 32 * 1024 * 1024 or source.resolve().parent != source.parent:
            raise ValueError(f"Invalid local UI export: {source}")
        if source.suffix == ".bmp":
            with source.open("rb") as file:
                if file.read(2) != b"BM":
                    raise ValueError(f"Expected a BMP in local UI export: {source}")
        shutil.copyfile(source, target)


def stage(game_dir, exports):
    game_dir = game_dir.resolve(strict=True)
    archive = next((path for path in game_dir.iterdir() if path.name.lower() == "master.dat" and path.is_file()), None)
    if archive is None:
        raise ValueError("master.dat is missing from the original Fallout installation")
    OUTPUT.mkdir(parents=True, exist_ok=True)
    destination = OUTPUT / "mobile-ui"
    with tempfile.TemporaryDirectory(prefix=".stage-", dir=OUTPUT) as workspace:
        temporary = Path(workspace)
        generated = temporary / "mobile-ui"
        generated.mkdir()
        Generator(Archive(archive), generated).generate()
        for export in exports:
            apply_export(generated, export)
        count = sum(path.is_file() for path in generated.rglob("*"))
        previous = temporary / "previous"
        if destination.exists():
            os.replace(destination, previous)
        try:
            os.replace(generated, destination)
        except OSError:
            if previous.exists():
                os.replace(previous, destination)
            raise
    print(f"Staged {count} mobile UI resources in {destination}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-dir", type=Path, required=True)
    parser.add_argument("--ui-export-dir", type=Path, action="append", default=[],
                        help="Overlay a local mobile-ui tree. Repeat to combine several historical exports.")
    args = parser.parse_args()
    try:
        stage(args.game_dir, args.ui_export_dir)
    except (OSError, KeyError, ValueError) as error:
        parser.exit(2, f"Mobile UI staging failed: {error}\n")
