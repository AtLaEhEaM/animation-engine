"""A person's own pictures in videos: props of the asset library that they approved, such as a product, a logo or a photo.

A video finds them by their names like the ready drawings, and before those. The name is the last part of the ID, so
prop.coffee_cup is a coffee cup, and its tags are other words for it.
"""
from .props import plain


def words(manifest):
    """{words: parts} of the newest version of each, for props.find()."""
    newest = {asset["id"]: asset for asset in manifest["assets"] if asset["type"] == "sprite" and asset["status"] == "approved" and asset["source"]["kind"] != "placeholder"}
    out = {}
    for id, asset in newest.items():
        part = {"shape": "picture", "asset": id, "x": 50, "y": 50, "w": round(100 * asset["width"] / asset["height"], 2), "h": 100, "of": round(asset["height"] * asset["scale"], 2)}
        for name in names(asset):
            if plain(name):
                out.setdefault(tuple(plain(name)), [part])
    return out


def names(asset):
    return [asset["id"].partition(".")[2].replace("_", " ").replace(".", " "), *asset.get("tags", [])]


def about(manifest, text):
    """The names of those that a text speaks of, for the model."""
    said, found = plain(text), []
    for asset in manifest["assets"]:
        if asset["type"] == "sprite" and asset["status"] == "approved" and asset["source"]["kind"] != "placeholder":
            for name in names(asset):
                wanted = plain(name)
                if wanted and any(said[i:i + len(wanted)] == wanted for i in range(len(said))):
                    found.append(names(asset)[0])
                    break
    return list(dict.fromkeys(found))[:12]
