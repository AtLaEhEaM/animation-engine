"""Draws the placeholder sprites and updates their entries in assets/manifest.json.

Usage: python tools/make_placeholder_assets.py        (needs: pip install pillow)

The results are committed, so this is only needed to change them. Approved versions never change: give a
changed sprite a new version and file name.
"""
import hashlib, json
from pathlib import Path

from PIL import Image, ImageDraw

ASSETS = Path(__file__).resolve().parent.parent / "assets"
SMOOTH = 4  # Drawn this many times larger, then reduced.


def canvas(width, height):
    image = Image.new("RGBA", (width * SMOOTH, height * SMOOTH), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    return image, lambda shape, box, **style: getattr(draw, shape)([v * SMOOTH for v in box], **style)


def finish(image):
    return image.resize((image.width // SMOOTH, image.height // SMOOTH), Image.LANCZOS)


def memory_chip():
    image, draw = canvas(400, 280)
    for i in range(8):
        x = 48 + i * 40
        draw("rectangle", (x, 8, x + 18, 272), fill="#C9A24B")
    draw("rounded_rectangle", (20, 40, 380, 240), radius=20 * SMOOTH, fill="#1F6F54")
    draw("rounded_rectangle", (44, 64, 356, 216), radius=12 * SMOOTH, fill="#173F33")
    for column in range(4):
        draw("rounded_rectangle", (64 + column * 72, 92, 120 + column * 72, 188), radius=6 * SMOOTH, fill="#0E1217")
    draw("ellipse", (328, 48, 344, 64), fill="#E6EDF3")
    return finish(image)


def status_light():
    # Four frames in a row: off, dim, bright, ring. White, so a tint gives the colour.
    image, draw = canvas(512, 128)
    for frame, (level, ring) in enumerate([(70, 0), (150, 0), (255, 0), (255, 1)]):
        x = frame * 128
        draw("ellipse", (x + 16, 16, x + 112, 112), fill=(40, 40, 40, 255))
        inset = 44 if ring else 26
        draw("ellipse", (x + inset, inset, x + 128 - inset, 128 - inset), fill=(level, level, level, 255))
    return finish(image)


def main():
    entries = []

    def add(asset_id, category, file, image, **extra):
        path = ASSETS / file
        path.parent.mkdir(parents=True, exist_ok=True)
        image.save(path)
        data = path.read_bytes()
        entries.append({
            "id": asset_id, "version": 1, "type": "sprite", "category": category, "path": file,
            "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data), "status": "approved",
            "width": image.width, "height": image.height, "has_alpha": True, "scale": 0.5,
            "source": {"kind": "placeholder"}, **extra})

    add("prop.memory_chip", "props", "props/memory_chip.png", memory_chip(), anchor=[200, 140], pivot=[200, 140])
    add("effect.status_light", "effects", "effects/status_light.png", status_light(), type="sprite_sheet",
        anchor=[64, 64], pivot=[64, 64], frames={"columns": 4, "rows": 1, "count": 4, "fps": 8})
    path = ASSETS / "manifest.json"
    manifest = json.loads(path.read_text("utf-8"))
    made = {entry["id"] for entry in entries}
    manifest["assets"] = entries + [entry for entry in manifest["assets"] if entry["id"] not in made]  # Sounds come from make_audio_assets.py.
    manifest["revision"] += 1
    path.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
