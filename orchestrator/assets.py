"""The asset library and its inbox (SPEC.md section 11). A file waits in assets/inbox until a person has looked at it.
Only then is it copied into the library. A version in the library is never changed: a new file under an old name
becomes the next version, and old projects keep the one they were made with."""
import hashlib, io, json, os, re, subprocess, threading

from .control import Missing, Refused
from .documents import file_digest, problems, read_json, replace, require, utc_now, write_bytes, write_json

LIMIT = 30_000_000  # Bytes of one file.
# What can be taken in: the start of its ID, its folder and category, and whether it is a picture.
TYPES = {"sprite": ("prop", "props", True), "sprite_sheet": ("effect", "effects", True), "background": ("environment", "environments", True),
         "audio_sfx": ("sfx", "audio", False), "audio_music": ("music", "audio", False)}
PICTURES, SOUNDS = (".png",), (".wav", ".ogg")


def look_alike(picture):
    """64 bits that stay nearly the same when a picture is scaled or saved again."""
    from PIL import Image
    flat = Image.new("RGBA", picture.size, (128, 128, 128, 255))
    flat.alpha_composite(picture.convert("RGBA"))
    small = flat.convert("L").resize((9, 8), Image.Resampling.BOX).tobytes()
    return sum(1 << i for i in range(64) if small[i + i // 8] > small[i + i // 8 + 1])


class Library:
    lock = threading.RLock()

    def __init__(self, config, store):
        self.config, self.store = config, store
        self.folder = config.path(config["paths"]["assets"])
        self.inbox = self.folder / "inbox"

    # ---- The library ----

    def manifest(self):
        path = self.folder / "manifest.json"
        return read_json(path) if path.exists() else {"schema_version": "1.0", "kind": "asset_manifest", "revision": 0, "assets": []}

    def file(self, id, version):
        """The file of a version, so that it can be shown."""
        found = next((a for a in self.manifest()["assets"] if a["id"] == id and a["version"] == version), None)
        path = (self.folder / found["path"]).resolve() if found else None
        if not path or not path.is_relative_to(self.folder.resolve()) or not path.is_file():
            raise Missing(f"The library has no version {version} of {id}.")
        return path

    # ---- The inbox ----

    def waiting(self):
        """What lies in the inbox, with what the checks found."""
        if not self.inbox.is_dir():
            return []
        files = [p for p in self.inbox.iterdir() if p.is_file() and not p.is_symlink() and not p.name.startswith(".") and not p.name.endswith((".report.json", ".about.json"))]
        assets = self.manifest()["assets"]
        return [self._entry(path, assets) for path in sorted(files, key=lambda p: (-p.stat().st_mtime, p.name))]

    def path(self, id):
        for path in self.inbox.iterdir() if self.inbox.is_dir() else ():
            if path.is_file() and not path.is_symlink() and self._id(path) == id:
                return path
        raise Missing("This file is no longer in the inbox.")

    @staticmethod
    def _id(path):
        return hashlib.sha256(path.name.encode()).hexdigest()[:16]

    def add(self, name, data, about=None):
        """Puts a file into the inbox and returns its entry. It does not replace another that waits there."""
        stem, dot, ending = re.split(r"[\\/]", name)[-1].rpartition(".")
        stem, ending = re.sub(r"[^A-Za-z0-9_.-]+", "_", stem).strip("._") or "file", dot + ending.lower()
        if ending not in PICTURES + SOUNDS:
            raise Refused("Only PNG pictures and WAV or OGG sounds can be added.")
        if not data or len(data) > LIMIT:
            raise Refused(f"The file is empty or larger than {LIMIT // 1_000_000} MB.")
        with self.lock:
            number, path = 1, self.inbox / (stem[:80] + ending)
            while path.exists():
                number += 1
                path = self.inbox / f"{stem[:80]}_{number}{ending}"
            if about:
                write_json(path.with_name(path.name + ".about.json"), about)
            write_bytes(path, data)
            return self._entry(path, self.manifest()["assets"])

    def _entry(self, path, assets):
        entry = {"id": self._id(path), "name": path.name, "bytes": path.stat().st_size, "problems": [], "warnings": []}
        about = path.with_name(path.name + ".about.json")
        if about.exists():
            entry["source"] = read_json(about)
        ending = path.suffix.lower()
        try:
            if ending not in PICTURES + SOUNDS:
                raise Refused("Only PNG pictures and WAV or OGG sounds can be added.")
            if entry["bytes"] > LIMIT:
                raise Refused(f"The file is larger than {LIMIT // 1_000_000} MB.")
            entry["sha256"] = file_digest(path)
            entry.update(self._picture(path, assets, entry["warnings"]) if ending in PICTURES else self._sound(path))
            twin = next((a for a in assets if a["sha256"] == entry["sha256"]), None)
            if twin:
                raise Refused(f"The library has exactly this file already, as {twin['id']}.")
        except Refused as error:
            entry["problems"].append(str(error))
        entry["suggestion"] = self._suggestion(path, entry)
        report = path.with_name(path.name + ".report.json")
        if entry["problems"]:
            text = json.dumps({"file": path.name, "problems": entry["problems"], "warnings": entry["warnings"]}, indent=2, ensure_ascii=False) + "\n"
            if not report.exists() or report.read_text("utf-8") != text:
                write_bytes(report, text.encode())
        else:
            report.unlink(missing_ok=True)
        return entry

    def _picture(self, path, assets, warnings):
        from PIL import Image
        try:
            with Image.open(path) as picture:
                if picture.format != "PNG":
                    raise Refused("The file is called .png but is something else.")
                if not all(8 <= side <= 8192 for side in picture.size):
                    raise Refused(f"The picture has {picture.width} × {picture.height} pixels. Each side has to be from 8 to 8192.")
                picture.load()
                solid = picture.convert("RGBA").getchannel("A").getextrema()[0] == 255
                mark = look_alike(picture)
                size = picture.size
        except (OSError, ValueError, SyntaxError, Image.DecompressionBombError):
            raise Refused("The picture is damaged.") from None
        if solid:
            warnings.append("It has no transparent parts. That is right for a background, but a prop will show as a rectangle.")
        for asset in assets:
            if asset["path"].endswith(".png") and (self.folder / asset["path"]).is_file():
                with Image.open(self.folder / asset["path"]) as other:
                    if (look_alike(other) ^ mark).bit_count() <= 4:
                        warnings.append(f"It looks almost like {asset['id']}, version {asset['version']}.")
        return {"kind": "picture", "width": size[0], "height": size[1], "has_alpha": not solid}

    def _sound(self, path):
        probe = self.config.tool("ffprobe")
        if not probe:
            raise Refused("FFprobe is missing, so sounds cannot be checked. Get it with: python tools/get_ffmpeg.py")
        done = subprocess.run([probe, "-v", "error", "-show_streams", "-show_format", "-of", "json", str(path)], capture_output=True, timeout=60)
        try:
            found = json.loads(done.stdout)
            stream = next(s for s in found["streams"] if s["codec_type"] == "audio")
            length, rate = round(float(found["format"]["duration"]) * 1000), int(stream["sample_rate"])
            right = found["format"]["format_name"] == path.suffix[1:].lower() and (stream["codec_name"] == "vorbis" or path.suffix.lower() == ".wav" and stream["codec_name"].startswith("pcm_"))
        except (ValueError, KeyError, StopIteration):
            raise Refused("The sound is damaged.") from None
        if not right:
            raise Refused("The sound has to be an uncompressed WAV or an OGG with Vorbis.")
        if length < 1:
            raise Refused("The sound is empty.")
        return {"kind": "sound", "duration_ms": length, "sample_rate": rate}

    def _suggestion(self, path, entry):
        words = re.sub(r"[^a-z0-9]+", "_", path.stem.lower()).strip("_") or "new"
        first, _, rest = words.partition("_")
        named = next((type for type, (prefix, *_) in TYPES.items() if prefix == first and rest), None)
        if entry.get("kind") == "sound":
            type = named if named and not TYPES[named][2] else "audio_music" if entry["duration_ms"] > 10000 else "audio_sfx"
        else:
            type = named if named and TYPES[named][2] else "background" if entry.get("width", 0) >= 1920 and not entry.get("has_alpha") else "sprite"
        return {"type": type, "asset_id": f"{TYPES[type][0]}.{rest if named == type else words}"[:80], "scale": 0.5}

    # ---- Decisions ----

    def approve(self, id, asset_id, type, scale=0.5, frames=None, tags=(), license=None, comment=None):
        """Copies a file of the inbox into the library and returns its entry in the manifest."""
        with self.lock:
            path, manifest = self.path(id), self.manifest()
            entry = self._entry(path, manifest["assets"])
            if entry["problems"]:
                raise Refused(" ".join(entry["problems"]))
            if type not in TYPES:
                raise Refused(f"The type has to be one of: {', '.join(TYPES)}.")
            prefix, category, is_picture = TYPES[type]
            if is_picture != (entry["kind"] == "picture"):
                raise Refused(f"A {entry['kind']} cannot be a {type}.")
            if not re.fullmatch(rf"{prefix}(\.[a-z0-9_]+)+", asset_id):
                raise Refused(f"The name has to begin with \"{prefix}.\" and go on with small letters, digits and _, for example {prefix}.coffee_cup.")
            before = [a for a in manifest["assets"] if a["id"] == asset_id]
            if before and before[-1]["type"] != type:
                raise Refused(f"{asset_id} is a {before[-1]['type']} already. Choose another name.")
            version = max((a["version"] for a in before), default=0) + 1
            target = f"{category}/{asset_id.partition('.')[2]}{f'.v{version}' if version > 1 else ''}{path.suffix.lower()}"
            if (self.folder / target).exists():
                raise Refused(f"assets/{target} exists already. Choose another name.")
            data = self._clean(path) if is_picture else path.read_bytes()
            made = {"id": asset_id, "version": version, "type": type, "category": category, "path": target, "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data), "status": "approved"}
            if is_picture:
                width, height = entry["width"], entry["height"]
                if type == "sprite_sheet":
                    if not frames or problems(frames, {"type": "object", "additionalProperties": False, "required": ["columns", "rows", "count", "fps"], "properties": {k: {"type": "integer", "minimum": 1} for k in ("columns", "rows", "count")} | {"fps": {"type": "number", "minimum": 1, "maximum": 60}}}):
                        raise Refused("A sprite sheet needs its columns, rows, number of pictures and pictures per second.")
                    if width % frames["columns"] or height % frames["rows"] or frames["count"] > frames["columns"] * frames["rows"]:
                        raise Refused("The sheet cannot be cut evenly into that many columns and rows, or has fewer pictures.")
                    width, height, made["frames"] = width // frames["columns"], height // frames["rows"], frames
                if not 0 < scale <= 10:
                    raise Refused("The scale has to be more than 0 and at most 10.")
                centre = [width / 2, height / 2]
                made.update(width=entry["width"], height=entry["height"], has_alpha=entry["has_alpha"], anchor=centre, pivot=centre, scale=scale)
            else:
                made["duration_ms"] = entry["duration_ms"]
            if tags:
                made["tags"] = list(tags)
            if license:
                made["license"] = license
            made["source"] = entry.get("source") or {"kind": "imported", "created_at": utc_now()}
            manifest["assets"].append(made)
            manifest["revision"] += 1
            try:
                require(manifest, "asset_manifest")
            except ValueError as error:
                raise Refused(str(error)) from None
            write_bytes(self.folder / target, data)
            try:
                write_json(self.folder / "manifest.json", manifest)  # Last, so that the library never names a file that is not there.
            except BaseException:
                (self.folder / target).unlink(missing_ok=True)
                raise
            self._decided(path, entry, "approved", comment)
            self._tidy(path)
            path.unlink(missing_ok=True)
            return made

    def reject(self, id, comment=None):
        """Moves a file out of the way, into inbox/rejected. It is not deleted."""
        with self.lock:
            path = self.path(id)
            self._decided(path, {"sha256": file_digest(path)}, "rejected", comment)
            (self.inbox / "rejected").mkdir(exist_ok=True)
            self._tidy(path)
            replace(path, self.inbox / "rejected" / path.name)

    def _decided(self, path, entry, decision, comment):
        self.store.run("INSERT INTO asset_reviews (file, sha256, decision, comment, decided_at) VALUES (?,?,?,?,?)", path.name, entry["sha256"], decision, comment, utc_now())
        self.store.event(f"The file {path.name} was {decision}." + (f" {comment}" if comment else ""), component="assets")

    @staticmethod
    def _tidy(path):
        for end in (".report.json", ".about.json"):
            path.with_name(path.name + end).unlink(missing_ok=True)

    @staticmethod
    def _clean(path):
        """The PNG as the engine wants it: 8 bits and sRGB. A file that is so already is kept as it is."""
        from PIL import Image, ImageCms
        with Image.open(path) as picture:
            profile = picture.info.get("icc_profile")
            if picture.mode in ("RGB", "RGBA") and not profile:
                return path.read_bytes()
            if picture.mode.startswith("I"):  # 16 bits of grey.
                picture = picture.convert("I").point(lambda value: value / 257).convert("L")
            clear = picture.convert("RGBA").getchannel("A").getextrema()[0] < 255
            picture = picture.convert("RGBA" if clear else "RGB")
            if profile:
                try:
                    picture = ImageCms.profileToProfile(picture, ImageCms.ImageCmsProfile(io.BytesIO(profile)), ImageCms.createProfile("sRGB"), outputMode=picture.mode)
                except (ImageCms.PyCMSError, OSError):
                    pass  # A profile that does not fit the picture. Its colours are taken as sRGB.
            picture.info.clear()
            out = io.BytesIO()
            picture.save(out, "PNG")
            return out.getvalue()
