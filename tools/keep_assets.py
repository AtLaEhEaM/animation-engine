"""After an update: puts the artwork that was added on this computer back into the list of the library.

Usage: python tools/keep_assets.py <assets folder>, which holds the new manifest.json and the one from before as manifest.old.json
"""
import json, sys
from pathlib import Path


def main():
    folder = Path(sys.argv[1])
    new, old = (json.loads((folder / name).read_text("utf-8")) for name in ("manifest.json", "manifest.old.json"))
    there = {(asset["id"], asset["version"]) for asset in new["assets"]}
    # A placeholder that is gone from the new version was replaced by its makers.
    kept = [asset for asset in old["assets"] if (asset["id"], asset["version"]) not in there and asset.get("source", {}).get("kind") != "placeholder" and (folder / asset["path"]).is_file()]
    if kept:
        new["assets"] += kept
        new["revision"] = max(new["revision"], old["revision"]) + 1
        draft = folder / "manifest.new.json"
        draft.write_text(json.dumps(new, indent=2, ensure_ascii=False) + "\n", "utf-8")
        draft.replace(folder / "manifest.json")
        print(f"Kept {len(kept)} pictures and sounds that were added here.")


if __name__ == "__main__":
    main()
