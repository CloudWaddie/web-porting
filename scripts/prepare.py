"""Prepare pinned browser assets. This script runs at setup time, not on the host."""
import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile
from urllib.request import urlopen
from zipfile import ZipFile

ROOT = Path(__file__).resolve().parents[1]
BOXED = "https://github.com/danoon2/Boxedwine/releases/download/26R1.0/Boxedwine26R1Web.zip"
MINDUSTRY = "https://github.com/khoichon/mindustry-web/releases/download/159.7/mindustry-offline.zip"
OPENTTD_REVISION = "25d7df0c634ad9eb59777bd31fed3050f5296bbf"
CAVE = "https://studiopixel.jp/binaries/dou_1006.zip"


def fetch(url, path, digest=None):
    path.parent.mkdir(parents=True, exist_ok=True)
    with urlopen(url, timeout=60) as response, path.open("wb") as output:
        shutil.copyfileobj(response, output)
    if digest:
        with path.open("rb") as input_file:
            actual = hashlib.file_digest(input_file, "sha256").hexdigest()
        if actual != digest:
            path.unlink()
            raise ValueError("Checksum mismatch for " + url)


def extract(archive, item, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    with archive.open(item) as source, destination.open("wb") as output:
        shutil.copyfileobj(source, output)


def main():
    options = argparse.ArgumentParser(description=__doc__)
    options.add_argument("--cave", action="store_true", help="download Studio Pixel’s unmodified Japanese freeware ZIP for local testing")
    args = options.parse_args()
    with tempfile.TemporaryDirectory(prefix="win32-web-") as directory:
        temp = Path(directory)
        if not all((ROOT / "runtime" / name).is_file() for name in ("boxedwine.js", "boxedwine-shell.js", "boxedwine.wasm", "wine11.zip")):
            print("Preparing Boxedwine 26R1 and Wine 11", flush=True)
            fetch(BOXED, temp / "boxedwine.zip", "ebc634e921f7c65980a7094f3efad84873cede8011eb7dd204446ff1de982945")
            with ZipFile(temp / "boxedwine.zip") as archive:
                for name in ("boxedwine-shell.js", "boxedwine.js", "boxedwine.wasm"):
                    extract(archive, "SingleThreaded/" + name, ROOT / "runtime" / name)
                extract(archive, "Wine11/boxedwine.zip", ROOT / "runtime/wine11.zip")

        mindustry_ready = ROOT / "games/mindustry/.prepared-159.7"
        if not mindustry_ready.exists():
            print("Preparing Mindustry 159.7", flush=True)
            fetch(MINDUSTRY, temp / "mindustry.zip", "210952457386c211c0aa3fd08253e17146346e5e63925efccd48bd5cfff3cbdf")
            with ZipFile(temp / "mindustry.zip") as archive:
                for item in archive.infolist():
                    path = Path(item.filename)
                    if item.is_dir() or path.parts[0] == "__MACOSX":
                        continue
                    if path.is_absolute() or ".." in path.parts:
                        raise ValueError("Unexpected archive member: " + item.filename)
                    extract(archive, item, ROOT / "games/mindustry" / path)

            mindustry_ready.touch()

        openttd_ready = ROOT / "games/openttd/.prepared-15.3"
        if not openttd_ready.exists():
            print("Preparing OpenTTD 15.3", flush=True)
            url = "https://codeload.github.com/swords02/openttd-online/zip/" + OPENTTD_REVISION
            fetch(url, temp / "openttd.zip")
            with ZipFile(temp / "openttd.zip") as archive:
                prefix = "openttd-online-" + OPENTTD_REVISION + "/"
                for item in archive.infolist():
                    if item.is_dir() or not item.filename.startswith(prefix + "play/"):
                        continue
                    path = Path(item.filename.removeprefix(prefix + "play/"))
                    if path.is_absolute() or ".." in path.parts:
                        raise ValueError("Unexpected archive member: " + item.filename)
                    if path.parts[0] in {"audio", "lang"} or path.name in {"openttd.js", "openttd.wasm", "openttd.data"}:
                        extract(archive, item, ROOT / "games/openttd" / path)
                extract(archive, prefix + "LICENSE", ROOT / "games/openttd/COPYING")

            openttd_ready.touch()

        if args.cave:
            fetch(CAVE, ROOT / "demo/dou_1006.zip", "68d0dfab0afa2bfb0c6f750638d6a8883576cbbe33f65be8ff51d74272d0eea0")
    print("Ready. Serve this directory with static HTTP hosting.")


if __name__ == "__main__":
    main()
