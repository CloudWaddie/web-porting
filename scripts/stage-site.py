"""Assemble the static GitHub Pages directory from prepared toolkit files."""
import argparse
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]


def main():
    args = argparse.ArgumentParser(description=__doc__)
    args.add_argument("destination", type=Path)
    args.add_argument("--with-cave", action="store_true", help="include your local freeware test archive")
    args.add_argument("--with-experimental", action="store_true", help="include the prepared WebWindows bundles")
    args.add_argument("--with-boxedwine64", action="store_true", help="include the prepared Boxedwine64 runtime")
    settings = args.parse_args()
    destination = settings.destination.resolve()
    if destination.exists():
        args.error("choose a new destination directory")

    entries = [
        ".nojekyll", "index.html", "style.css", "app.js", "profiles.js", "isolation.js",
        "runtime", "advanced", "games/mindustry", "games/openttd", "THIRD_PARTY.md"
    ]
    for required in ("runtime/boxedwine.wasm", "runtime/wine11.zip", "games/mindustry/mindustry.js", "games/openttd/openttd.wasm"):
        if not (ROOT / required).is_file():
            args.error("run scripts/prepare.py before staging")
    if settings.with_cave:
        entries.append("demo/dou_1006.zip")
    if settings.with_experimental:
        entries.append("engines/webwindows")
    if settings.with_boxedwine64:
        entries.append("engines/boxedwine64")
        if not (ROOT / "engines/boxedwine64/runtime/boxedwine64.wasm").is_file():
            args.error("run scripts/prepare-boxedwine64.py before staging Boxedwine64")
    else:
        entries.extend(("engines/boxedwine64/index.html", "engines/boxedwine64/local.js"))
    for entry in entries:
        if not (ROOT / entry).exists():
            args.error(f"missing prepared asset {entry}")
    for entry in entries:
        source = ROOT / entry
        target = destination / entry
        if source.is_dir():
            shutil.copytree(source, target)
        else:
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)
    print(f"Static site staged at {destination}")


if __name__ == "__main__":
    main()
