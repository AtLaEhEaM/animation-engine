"""JSON files, their schemas and hashes. Everything the stages pass to each other goes through here."""
import functools, hashlib, json, os, re, tempfile, time
from pathlib import Path

HOME = Path(__file__).resolve().parent.parent


@functools.cache
def _schemas():
    from referencing import Registry, Resource
    all = {p.name.split(".")[0]: json.loads(p.read_text("utf-8")) for p in (HOME / "schemas").glob("*.schema.json")}
    return all, Registry().with_resources([(s["$id"], Resource.from_contents(s)) for s in all.values()])


def schema(kind):
    return _schemas()[0][kind]


def problems(document, wanted, limit=12):
    """What is wrong with a document, in words a model can act on. `wanted` is a schema or the kind of a file."""
    from jsonschema import Draft7Validator
    wanted = schema(wanted) if isinstance(wanted, str) else wanted
    out = []
    for error in sorted(Draft7Validator(wanted, registry=_schemas()[1]).iter_errors(document), key=lambda e: [str(p) for p in e.absolute_path]):
        where = "/".join(map(str, error.absolute_path))
        out.append(f"{where or 'the document'}: {error.message[:200]}")
    return out[:limit]


def require(document, kind):
    wrong = problems(document, kind)
    if wrong:
        raise ValueError(f"This is not a valid {kind}: " + "; ".join(wrong))
    return document


def read_json(path):
    return json.loads(Path(path).read_text("utf-8"))


def intact(path):
    """Whether a file is there and is not what a power cut leaves behind: nothing, or zeros where the contents should be."""
    try:
        with open(path, "rb") as file:
            return bool(file.read(64).strip(b"\0"))
    except OSError:
        return False


def read_or_none(path):
    """A JSON file of ours that can be made again, or None if it is missing or damaged."""
    try:
        return read_json(path)
    except (OSError, ValueError):
        return None


def settle(path):
    """Waits until a file is on the disk and not only in memory, where a power cut would lose it."""
    with open(path, "r+b") as file:
        os.fsync(file.fileno())


def replace(source, target):
    """os.replace, with patience for Windows, where a virus scanner or player may hold the old file for a moment."""
    for wait in (0.05, 0.1, 0.2, 0.4, 0.8, None):
        try:
            return os.replace(source, target)
        except PermissionError:
            if wait is None:
                raise
            time.sleep(wait)


def write_bytes(path, data):
    """Writes a whole file or nothing."""
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    handle, name = tempfile.mkstemp(dir=path.parent, prefix="." + path.name, suffix=".tmp")
    try:
        with os.fdopen(handle, "wb") as file:
            file.write(data)
            file.flush()
            os.fsync(file.fileno())
        replace(name, path)
    except BaseException:
        Path(name).unlink(missing_ok=True)
        raise


def write_json(path, document):
    write_bytes(path, (json.dumps(document, indent=2, ensure_ascii=False) + "\n").encode())


def digest(*parts):
    """One SHA-256 over values and the contents of files. The same inputs always give the same digest."""
    out = hashlib.sha256()
    for part in parts:
        if isinstance(part, Path):
            data = file_digest(part) if part.is_file() else "missing"
        else:
            data = json.dumps(part, sort_keys=True, ensure_ascii=False)
        out.update(data.encode() + b"\n")
    return out.hexdigest()


def file_digest(path):
    with open(path, "rb") as file:
        return hashlib.file_digest(file, "sha256").hexdigest()


def utc_now():
    return time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())


def slug(text, fallback="item"):
    """An ID as common.schema.json wants it."""
    out = re.sub(r"[^a-z0-9]+", "_", str(text).lower()).strip("_")
    return ((out if out[:1].isalpha() else f"n{out}") if out else fallback)[:40].strip("_")
