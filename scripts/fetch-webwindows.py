"""Fetch a matching static WebWindows release for local compatibility testing."""
import concurrent.futures
import json
from pathlib import Path
import subprocess
import sys
from urllib.request import urlopen

REVISION = "5c845c1b45659cfb5ed00a0da5d3870025c022f3"
HOST = "https://webwindows-lyart.vercel.app/"
destination = Path(sys.argv[1]).resolve()
source = Path(sys.argv[2]).resolve()
revision = subprocess.check_output(["git", "-C", source, "rev-parse", "HEAD"], text=True).strip()
if revision != REVISION or urlopen(HOST + "version.txt", timeout=20).read().decode().strip() != REVISION:
    raise SystemExit("The source and published WebWindows build must match the pinned revision.")

def fetch(path):
    target = destination / path
    if target.is_file():
        return
    target.parent.mkdir(parents=True, exist_ok=True)
    try:
        data = urlopen(HOST + path, timeout=45).read()
    except Exception as error:
        raise RuntimeError(f"Could not fetch {path}: {error}") from error
    target.write_bytes(data)

files = {
    "version.txt",
    "target/wasm32-unknown-unknown/release-wasm/wwt_wasm.wasm",
    "runtime/d3dgpu/pkg/d3dgpu_web.js",
    "runtime/d3dgpu/pkg/d3dgpu_web_bg.wasm",
}
for name in ("web", "wine", "d3dgpu"):
    for path in (source / "runtime" / name).glob("*"):
        if path.suffix in {".js", ".mjs", ".html", ".json"} and path.name != "serve.mjs":
            files.add(path.relative_to(source).as_posix())
for path in (source / "runtime").glob("*.mjs"):
    files.add(path.relative_to(source).as_posix())
for sample in json.loads((source / "runtime/web/samples.json").read_text()):
    files.add(sample["path"])

for bundle in ("wine-bundle", "wine-bundle64", "wine-bundle64-m32"):
    base = "target/" + bundle + "/"
    fetch(base + "manifest.json")
    manifest = json.loads((destination / base / "manifest.json").read_text())
    paths = [*[manifest[k] for k in ("heap", "strings") if k in manifest], *manifest["system32"], *manifest["programs"]]
    paths += manifest["nls"]
    paths += [value for filename in manifest["dlls"].values() for key, value in filename.items() if key in {"pe", "wasm"}]
    paths += [value for key, value in manifest["unix"].items() if key != "data"]
    paths += list(manifest["unix"]["data"].values())
    files.update(base + path for path in paths)

with concurrent.futures.ThreadPoolExecutor(max_workers=12) as pool:
    list(pool.map(fetch, sorted(files)))
(destination / "runtime/web/apps.json").write_text("[]\n")
print(f"Prepared {len(files)} matching WebWindows assets.")
