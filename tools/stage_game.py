"""Prepare a local APK build from the user's installed English Fallout 1 data."""

import argparse
from contextlib import ExitStack
import hashlib
import json
from pathlib import Path
import re
import stat
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[1]
ARTIFACTS = ROOT / "artifacts"
DESTINATION = ARTIFACTS / "packaged-assets" / "fallout-content"
MAX_BYTES = 2 * 1024**3
REQUIRED = ("master.dat", "critter.dat")
SCRIPT_NAMES = (
    "bitsbob", "cocdoor", "gabriel", "gizmo", "hallded1", "harry", "hotelmap",
    "hubdwntn", "junkcas", "junkent", "killian", "laripper", "lars", "master1",
    "master2", "morph", "mstmerch", "nh2opump", "raidmap", "razor", "rhomdoor",
    "slappy", "tandi", "v13cave",
)
MESSAGE_PATHS = (
    "data/text/english/dialog/razor.msg",
    "data/text/english/game/combat.msg",
    "data/text/english/game/lsgame.msg",
    "data/text/english/game/map.msg",
)


def is_reparse_point(path_stat):
    return bool(
        getattr(path_stat, "st_file_attributes", 0)
        & stat.FILE_ATTRIBUTE_REPARSE_POINT
    )


def find_resource(root, relative, is_directory=False):
    """Resolve a fixed logical path regardless of the installation's casing."""
    current = root
    components = relative.split("/")
    for index, component in enumerate(components):
        matches = [
            entry for entry in current.iterdir()
            if entry.name.casefold() == component.casefold()
        ]
        if not matches:
            return None
        if len(matches) != 1:
            raise ValueError(f"Ambiguous case for {relative} in {current}")
        current = matches[0]
        path_stat = current.lstat()
        last_component = index == len(components) - 1
        expected_type = stat.S_ISREG if last_component and not is_directory else stat.S_ISDIR
        if is_reparse_point(path_stat) or not expected_type(path_stat.st_mode):
            raise ValueError(f"Expected an ordinary file or directory: {current}")
    return current


def original_resources(root):
    selected = {}
    for relative in REQUIRED:
        path = find_resource(root, relative)
        if path is None or path.stat().st_size == 0:
            raise ValueError(f"Missing or empty {relative} in {root}")
        selected[relative] = path

    optional = [f"data/scripts/{name}.int" for name in SCRIPT_NAMES] + list(MESSAGE_PATHS)
    for relative in optional:
        if path := find_resource(root, relative):
            selected[relative] = path

    # Some installations place the soundtrack outside data/.
    # The Android runtime reads it from data/sound/music/ with uppercase names.
    for directory in ("data/sound/music", "sound/music", "music"):
        current = find_resource(root, directory, is_directory=True)
        if current is None:
            continue
        music = {}
        for path in current.iterdir():
            name = path.name.upper()
            if not re.fullmatch(r"[A-Z0-9_]{1,8}\.ACM", name):
                continue
            if name in music:
                raise ValueError(f"Ambiguous music file in {current}: {name}")
            path_stat = path.lstat()
            if is_reparse_point(path_stat) or not stat.S_ISREG(path_stat.st_mode):
                raise ValueError(f"Expected an ordinary ACM file: {path}")
            music[name] = path
        for name, path in music.items():
            selected.setdefault(f"data/sound/music/{name}", path)
    return selected


def fingerprint(path, destination=None):
    digest = hashlib.sha256()
    size = 0
    with ExitStack() as stack:
        source = stack.enter_context(path.open("rb"))
        output = None
        if destination is not None:
            destination.parent.mkdir(parents=True, exist_ok=True)
            output = stack.enter_context(destination.open("xb"))
        for block in iter(lambda: source.read(1024 * 1024), b""):
            digest.update(block)
            size += len(block)
            if output is not None:
                output.write(block)
    return {"bytes": size, "sha256": digest.hexdigest()}


def describe(selected, output=None):
    total = sum(path.stat().st_size for path in selected.values())
    if not 0 < total <= MAX_BYTES or len(selected) > 5000:
        raise ValueError("Game resources exceed the Android installer's limits")
    files = [
        {"path": name, **fingerprint(path, output / name if output else None)}
        for name, path in sorted(selected.items())
    ]
    copied_bytes = sum(file["bytes"] for file in files)
    if copied_bytes != total:
        raise ValueError("Game data changed while preparing the APK resources")
    payload = json.dumps({"schema": 1, "files": files}, sort_keys=True, separators=(",", ":"))
    return {
        "schema": 1,
        "content_id": hashlib.sha256(payload.encode("utf-8")).hexdigest(),
        "total_bytes": copied_bytes,
        "files": files,
    }


def manifest_bytes(manifest):
    return (json.dumps(manifest, indent=2) + "\n").encode("utf-8")


def verify_existing(manifest):
    expected = {file["path"] for file in manifest["files"]} | {"asset-manifest.json"}
    actual = set()
    for path in DESTINATION.rglob("*"):
        path_stat = path.lstat()
        if is_reparse_point(path_stat) or stat.S_ISLNK(path_stat.st_mode):
            raise ValueError(f"Unexpected link in existing package: {path}")
        if stat.S_ISREG(path_stat.st_mode):
            actual.add(path.relative_to(DESTINATION).as_posix())
        elif not stat.S_ISDIR(path_stat.st_mode):
            raise ValueError(f"Unexpected entry in existing package: {path}")
    if actual != expected:
        raise ValueError(f"Packaged resources differ. Clear the generated folder: {DESTINATION}")
    if (DESTINATION / "asset-manifest.json").read_bytes() != manifest_bytes(manifest):
        raise ValueError(f"Different game data already staged. Clear the generated folder: {DESTINATION}")
    for file in manifest["files"]:
        path = DESTINATION / file["path"]
        if fingerprint(path) != {"bytes": file["bytes"], "sha256": file["sha256"]}:
            raise ValueError(f"Packaged resource has changed. Clear the generated folder: {DESTINATION}")


def stage(root):
    root = root.resolve(strict=True)
    if not root.is_dir():
        raise ValueError(f"Expected a Fallout installation directory: {root}")
    if root == DESTINATION or root.is_relative_to(ARTIFACTS):
        raise ValueError("Choose the original game installation, outside the generated artifact directory")

    for path in (ARTIFACTS, DESTINATION.parent, DESTINATION):
        if path.exists() or path.is_symlink():
            path_stat = path.lstat()
            if is_reparse_point(path_stat) or not stat.S_ISDIR(path_stat.st_mode):
                raise ValueError(f"Expected an ordinary output directory: {path}")

    selected = original_resources(root)
    if DESTINATION.exists():
        manifest = describe(selected)
        verify_existing(manifest)
    else:
        DESTINATION.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(prefix="fallout-content-", dir=DESTINATION.parent) as temporary:
            prepared = Path(temporary) / "prepared"
            prepared.mkdir()
            manifest = describe(selected, prepared)
            (prepared / "asset-manifest.json").write_bytes(manifest_bytes(manifest))
            prepared.rename(DESTINATION)

    return {
        "content_id": manifest["content_id"],
        "manifest_sha256": hashlib.sha256(manifest_bytes(manifest)).hexdigest(),
        "files": len(manifest["files"]),
        "total_bytes": manifest["total_bytes"],
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game-dir", type=Path, required=True,
                        help="installed English Fallout 1 directory with master.dat and critter.dat")
    args = parser.parse_args()
    try:
        print(json.dumps(stage(args.game_dir)))
    except (OSError, ValueError) as error:
        print(f"Could not stage game resources: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
