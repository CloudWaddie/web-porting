"""Install a locally built Boxedwine64 runtime and its verified Wine assets."""
import argparse
import hashlib
import json
import re
from pathlib import Path
import shutil
import subprocess
import tempfile
from urllib.request import urlopen
from zipfile import ZipFile, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
DESTINATION = ROOT / "engines/boxedwine64/runtime"
REVISION = "58ecb0fffdd11e05bb62e7f0e80dd1af7c6402a4"
ASSET_URL = "https://andrewnakas.github.io/Boxedwine64/"
ASSETS = {
    "glibc-rootfs64.zip": "1b3280c9868e39bc391141980c677b0e18b0b65c862896eefe313cb93918dd8f",
    "glibc-rootfs64.zip.manifest.json": "344bddf58e7a36d5b0dcbb5995931c9b2304d5d9a5ceea91aed2a9c1a7e63c36",
    "prefix64.zip": "edcad905f6c1b55b739b36bbcb532bc0612d97b77cef209511499284f955e119",
    "wine64.zip.manifest.json": "af35d61ed9ef1a779c0a1fa3b3a7048dffbbf6eb9386ddadb44a4109374a17e4",
    "wine64.zip.part000": "51d85632de7e249759bd51fb852494c3025b7c3e1707c3c9c538197d03ef1107",
    "wine64.zip.part001": "b5830180a7aa03e1548e8e34786774f524b6706dfc95c565d432fcf42448fb15",
    "wine64.zip.part002": "98ffc8b0e78ab41082bb2a1e73769856cc0109948455df9e38e38bb89e31d9bf",
}

TRIMMED_PREFIX_SHA256 = "7aa78f471f639ec2067b6695244d25d1b568cc8ec4399e3bac235ccc8f846e4e"


def trim_prefix_archive(path):
    # The upstream demonstration prefix carries duplicate HxD installers and a
    # Doom WAD (~15 MB compressed). They are debugging/demo debris, not part of
    # the Wine prefix Geometry Dash needs, so strip them before deployment.
    trimmed = path.with_suffix(".trimmed.zip")
    with ZipFile(path) as source, ZipFile(trimmed, "w", compression=ZIP_DEFLATED, compresslevel=9) as output:
        for info in source.infolist():
            lower = info.filename.lower()
            if "hxd" in lower or lower.endswith("doom1.wad"):
                continue
            output.writestr(info, source.read(info))
    trimmed.replace(path)
    manifest = path.with_suffix(".zip.manifest.json")
    size = path.stat().st_size
    manifest.write_text(json.dumps({"name": path.name, "totalBytes": size, "chunkBytes": size, "parts": [path.name]}, separators=(",", ":")) + "\n")


FASTCLOCK_GLIBC_SHA256 = "ffdd473d0d92995801a96200b7783b7a6272deaa7bc159910348e58c6d36bf45"


def patch_glibc_archive(path):
    # glibc clock_gettime normally enters the kernel syscall layer for every
    # call. Geometry Dash/cocos2d calls this path many times per frame through
    # Wine's performance counter implementation. Replace the body with a tiny
    # userspace conversion from CPU64's real microsecond RDTSC counter. This
    # preserves monotonic real time for valid timespec pointers while avoiding
    # dozens of emulated syscall-path instructions per call.
    fastclock = bytes.fromhex(
        "4885f674170f314889164869c000ca9a3b48c1e820"
        "4889460831c0c3b8ffffffffc3"
    )
    clock_off = 0xcf420
    with ZipFile(path) as source:
        entries = [(info, source.read(info)) for info in source.infolist()]
    patched = False
    already = False
    rewritten = path.with_suffix(".fastclock.zip")
    with ZipFile(rewritten, "w", compression=ZIP_DEFLATED, compresslevel=9) as output:
        for info, data in entries:
            if info.filename == "lib/x86_64-linux-gnu/libc.so.6":
                data = bytearray(data)
                if bytes(data[clock_off:clock_off + len(fastclock)]) == fastclock:
                    already = True
                else:
                    expected = bytes.fromhex("488b05713a1000488b80e00200004885c0")
                    if bytes(data[clock_off:clock_off + len(expected)]) != expected:
                        raise ValueError("unexpected libc clock_gettime prologue")
                    data[clock_off:clock_off + len(fastclock)] = fastclock
                    for pos in range(clock_off + len(fastclock), clock_off + 0x70):
                        data[pos] = 0x90
                    patched = True
                data = bytes(data)
            output.writestr(info, data)
    if patched:
        rewritten.replace(path)
    else:
        rewritten.unlink()
    if not (patched or already):
        raise ValueError("glibc-rootfs64.zip is missing lib/x86_64-linux-gnu/libc.so.6")
    size = path.stat().st_size
    manifest = path.with_suffix(".zip.manifest.json")
    manifest.write_text(json.dumps({"name": path.name, "totalBytes": size, "chunkBytes": size, "parts": [path.name]}, separators=(",", ":")) + "\n")


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            h.update(chunk)
    return h.hexdigest()


def copy_patched(source, patch, workspace, relative):
    target = workspace / relative
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source / relative, target)
    subprocess.run(["patch", "--batch", "--forward", "-p1", "-i", str(ROOT / "advanced" / patch)], cwd=workspace, check=True)
    return target


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="pinned Boxedwine64 source checkout")
    parser.add_argument("--assets", type=Path, help="read verified Wine assets from a local directory")
    args = parser.parse_args()
    source = args.source.resolve()
    actual_revision = subprocess.check_output(["git", "-C", source, "rev-parse", "HEAD"], text=True).strip()
    if actual_revision != REVISION:
        parser.error("expected Boxedwine64 revision " + REVISION)
    build = source / "project/emscripten/Build/Wasm64Mt"
    if not all((build / name).is_file() for name in ("boxedwine64.js", "boxedwine64.wasm")):
        parser.error("build Boxedwine64 with make wasm64-mt first")

    DESTINATION.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="toolkit-boxedwine64-", dir=DESTINATION) as temporary:
        stage = Path(temporary)
        launcher = copy_patched(source, "boxedwine64-local-boot.patch", stage, "project/emscripten/wine64-launcher.js")
        guest_shim = copy_patched(source, "boxedwine64-framebuffer.patch", stage, "tools/rootfs64/libgl64/libgl64.c")
        shutil.copyfile(source / "tools/rootfs64/libgl64/libgl64_stubs.h", guest_shim.with_name("libgl64_stubs.h"))
        library = stage / "libGL.so.1"
        # The guest CPU implements the baseline x86-64 ISA through SSE4.2, but
        # not AVX. Some host GCC builds otherwise use AVX when auto-vectorizing
        # the shim's memset-like prologues, which kills the first glX call.
        subprocess.run([
            "x86_64-linux-gnu-gcc", "-shared", "-fPIC", "-O2", "-fvisibility=hidden",
            "-march=x86-64", "-mno-avx", "-mno-avx2",
            "-nostdlib", "-ffreestanding", "-Wl,-soname,libGL.so.1", "-o", library, guest_shim,
        ], check=True)
        alsa_library = stage / "libasound.so.2"
        # Geometry Dash uses WineALSA only as a route back into /dev/dsp. The
        # full glibc libasound loads its generic config/plugin/oss stack, whose
        # worker threads dominated guest CPU during startup. Replace it with a
        # tiny version-compatible direct-OSS implementation in the runtime
        # overlay; the original rootfs remains byte-for-byte unchanged.
        subprocess.run([
            "x86_64-linux-gnu-gcc", "-shared", "-fPIC", "-O2",
            "-march=x86-64", "-mno-avx", "-mno-avx2",
            "-Wl,-soname,libasound.so.2",
            "-Wl,--version-script=" + str(ROOT / "advanced" / "miniasound.map"),
            "-o", alsa_library, ROOT / "advanced" / "miniasound.c",
        ], check=True)
        true_source = stage / "bw64true.c"
        true_source.write_text("int main(void) { return 0; }\n")
        true_binary = stage / "bw64true"
        subprocess.run([
            "x86_64-linux-gnu-gcc", "-static", "-Os", "-s", "-o", true_binary, true_source,
        ], check=True)
        overlay = stage / "toolkit-gl-shim.zip"
        with ZipFile(overlay, "w", compression=ZIP_DEFLATED, compresslevel=9) as archive:
            for base in ("lib", "usr/lib"):
                archive.write(library, base + "/x86_64-linux-gnu/libGL.so.1")
                archive.write(alsa_library, base + "/x86_64-linux-gnu/libasound.so.2")
            archive.write(true_binary, "bin/bw64true")
        manifest = overlay.with_suffix(".zip.manifest.json")
        manifest.write_text(json.dumps({"totalBytes": overlay.stat().st_size, "parts": [overlay.name]}))

        for name, expected in ASSETS.items():
            cached = DESTINATION / name
            cache_digest = TRIMMED_PREFIX_SHA256 if name == "prefix64.zip" else (FASTCLOCK_GLIBC_SHA256 if name == "glibc-rootfs64.zip" else expected)
            if cached.is_file() and digest(cached) == cache_digest:
                continue
            fetched = stage / name
            if args.assets:
                shutil.copyfile(args.assets / name, fetched)
            else:
                with urlopen(ASSET_URL + name, timeout=60) as response, fetched.open("wb") as output:
                    shutil.copyfileobj(response, output)
            if digest(fetched) != expected:
                raise ValueError("Unexpected Boxedwine64 asset contents: " + name)
            if name == "prefix64.zip":
                trim_prefix_archive(fetched)
                if digest(fetched) != TRIMMED_PREFIX_SHA256:
                    raise ValueError("Unexpected trimmed prefix64.zip contents")
            fetched.replace(cached)

        patch_glibc_archive(DESTINATION / "glibc-rootfs64.zip")

        # Re-split Wine into smaller parts. The service worker satisfies a
        # lazy range by completing the containing part; upstream's 90 MiB
        # parts therefore turned one small DLL read into a 90 MiB wait.
        wine_parts = sorted(DESTINATION.glob("wine64.zip.part*"))
        if wine_parts:
            originals = []
            for part in wine_parts:
                old = part.with_name(part.name + ".old")
                part.replace(old)
                originals.append(old)
            wine_parts = originals
            chunk_size = 16 * 1024 * 1024
            total = 0
            for part in wine_parts:
                total += part.stat().st_size
            # Slim the logical Wine archive before re-splitting it. Geometry
            # Dash uses OpenGL through cocos2d, FMOD audio through winmm, and
            # bundled MSVC/runtime DLLs. It never starts Wine's Direct3D,
            # DirectSound/XAudio, media, HTML/XML, MSI, Internet, or legacy
            # Visual C++ helper stacks. Those DLL families account for roughly
            # 117 MB of the compressed download and would otherwise be
            # prefetched by the service worker even though the game cannot use
            # them.
            combined = stage / "wine64-combined.zip"
            with combined.open("wb") as combined_out:
                for part in wine_parts:
                    with part.open("rb") as part_source:
                        shutil.copyfileobj(part_source, combined_out)
            slimmed = stage / "wine64-slim.zip"
            unused_wine_dll = re.compile(
                r"usr/lib/x86_64-linux-gnu/wine/x86_64-windows/"
                r"(?:crtdll|d2d1|d3d[^/]*|ddraw|dmime|dsound|evr|ieframe|jscript|"
                r"mf(?:|plat|readwrite)|mp3dmod|msdaps|mshtml|msi|"
                r"msvcp(?:60|70|71|80|90|100|110|120)|"
                r"msvcr(?:70|71|80|90|100|110|120)|msvcrtd|msxml\d*|quartz|"
                r"urlmon|vbscript|wbemprox|webservices|wined3d|winegstreamer|"
                r"wininet|xactengine[^/]*|xaudio2_[^/]*|"
                r"amstream|avicap32|avifil32|cryptui|dinput|dinput8|dmstyle|"
                r"dmsynth|dmusic|dplayx|dwrite|dxgi|gdiplus|inetcomm|mscoree|"
                r"oledb32|qasf|qcap|qedit|riched20|riched32|taskschd|"
                r"windows\.gaming\.input|wldap32|wmphoto|wow64)\.dll$",
                re.IGNORECASE,
            )
            boot_order_file = Path(__file__).with_name("wine64-boot-order.txt")
            boot_order = {}
            if boot_order_file.is_file():
                boot_order = {
                    line.strip(): index
                    for index, line in enumerate(boot_order_file.read_text(encoding="utf-8").splitlines())
                    if line.strip()
                }
            runtime_whitelist_file = Path(__file__).with_name("wine64-runtime-whitelist.txt")
            runtime_whitelist = set()
            if runtime_whitelist_file.is_file():
                runtime_whitelist = {
                    line.strip()
                    for line in runtime_whitelist_file.read_text(encoding="utf-8").splitlines()
                    if line.strip()
                }
            with ZipFile(combined) as source_zip, ZipFile(slimmed, "w", compression=ZIP_DEFLATED, compresslevel=6) as output_zip:
                infos = sorted(source_zip.infolist(), key=lambda info: boot_order.get(info.filename, len(boot_order)))
                for info in infos:
                    if unused_wine_dll.match(info.filename):
                        continue
                    # Runtime tracing of the actual Geometry Dash boot/loading path
                    # shows only a small closure of Wine's PE binaries is ever opened.
                    # Keep those plus the boot/service/input drivers; omit the hundreds
                    # of unused control-panel, legacy-app, printer, network, and gamepad
                    # helper binaries that account for most of the remaining download.
                    if (runtime_whitelist and "/x86_64-windows/" in info.filename and
                            info.filename not in runtime_whitelist):
                        continue
                    data = source_zip.read(info)
                    # ucrtbase memcpy/memmove normally copies 64 bytes per
                    # iteration through SSE instructions, which is extremely
                    # expensive under the x86-to-wasm JIT.  Keep Wine's exact
                    # overlap test, then implement the safe forward case with
                    # REP MOVSB; the emulated CPU already executes that form as
                    # one host bulk copy.  Backward/overlapping memmove still
                    # uses Wine's original backward path.
                    if info.filename == "usr/lib/x86_64-linux-gnu/wine/x86_64-windows/ucrtbase.dll":
                        patch_off = 0x64527
                        expected = bytes.fromhex("4983f8040f82ce000000")
                        replacement = bytes.fromhex("4889c84c89c1f3a45f5ec3")
                        if bytes(data[patch_off:patch_off + len(expected)]) != expected:
                            raise ValueError("unexpected ucrtbase sse2_memmove bytes")
                        data = bytearray(data)
                        data[patch_off:patch_off + len(replacement)] = replacement
                        for pos in range(patch_off + len(replacement), 0x64540):
                            data[pos] = 0x90
                        # memset gets the same treatment through REP STOSB,
                        # preserving its exact argument/return registers while
                        # letting the CPU emulator use its host bulk-fill path.
                        memset_off = 0x6a180
                        memset_expected = bytes.fromhex("4889c80fb6d248b901")
                        memset_replacement = bytes.fromhex("57 49 89 c9 0f b6 c2 4c 89 c1 4c 89 cf f3 aa 4c 89 c8 5f c3")
                        if bytes(data[memset_off:memset_off + len(memset_expected)]) != memset_expected:
                            raise ValueError("unexpected ucrtbase memset bytes")
                        data[memset_off:memset_off + len(memset_replacement)] = memset_replacement
                        for pos in range(memset_off + len(memset_replacement), memset_off + 0x20):
                            data[pos] = 0x90
                        data = bytes(data)
                    # Browser builds cannot expose real XInput devices through
                    # Wine's Linux input stack, but cocos2d/GLFW still polls
                    # XInputGetState every frame.  Replace the service-scanning
                    # Wine DLL with a tiny deterministic no-controller stub;
                    # keyboard/mouse input is independent and unaffected.
                    if info.filename == "usr/lib/x86_64-linux-gnu/wine/x86_64-windows/xinput1_4.dll":
                        data = (Path(__file__).parent.parent / "advanced" / "xinput1_4.dll").read_bytes()
                    # Wine ships its Windows binaries with large .debug_* sections.
                    # Windows never loads them; stripping debug metadata preserves
                    # functionality while removing roughly half of the compressed
                    # Wine payload (measured about 47 MB across the archive).
                    if ("/x86_64-windows/" in info.filename and
                            info.filename.endswith((".dll", ".exe", ".sys", ".drv"))):
                        stripped = None
                        temp_name = None
                        try:
                            with tempfile.NamedTemporaryFile(delete=False) as temp:
                                temp.write(data)
                                temp_name = temp.name
                            result = subprocess.run(
                                ["strip", "--strip-debug", temp_name],
                                stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL,
                                timeout=15,
                            )
                            if result.returncode == 0:
                                candidate = Path(temp_name).read_bytes()
                                if len(candidate) > 512:
                                    stripped = candidate
                        except Exception:
                            stripped = None
                        finally:
                            if temp_name:
                                try:
                                    Path(temp_name).unlink()
                                except FileNotFoundError:
                                    pass
                        if stripped is not None:
                            data = stripped
                    output_zip.writestr(info, data)
            wine_parts = [slimmed]
            total = slimmed.stat().st_size

            new_parts = []
            out_index = 0
            out_file = None
            used = 0
            for part in wine_parts:
                with part.open("rb") as part_source:
                    while True:
                        if out_file is None or used == chunk_size:
                            if out_file is not None:
                                out_file.close()
                            name = f"wine64.zip.part{out_index:03d}"
                            new_parts.append(name)
                            out_file = (DESTINATION / name).open("wb")
                            out_index += 1
                            used = 0
                        data = part_source.read(min(1024 * 1024, chunk_size - used))
                        if not data:
                            break
                        out_file.write(data)
                        used += len(data)
            if out_file is not None:
                out_file.close()
            for part in originals + wine_parts:
                part.unlink()
            (DESTINATION / "wine64.zip.manifest.json").write_text(json.dumps({"name": "wine64.zip", "totalBytes": total, "chunkBytes": chunk_size, "parts": new_parts}, separators=(",", ":")) + "\n")

        prefix = DESTINATION / "prefix64.zip"
        if prefix.is_file():
            size = prefix.stat().st_size
            (DESTINATION / "prefix64.zip.manifest.json").write_text(json.dumps({"name": prefix.name, "totalBytes": size, "chunkBytes": size, "parts": [prefix.name]}, separators=(",", ":")) + "\n")

        for path in (launcher, overlay, manifest, build / "boxedwine64.js", build / "boxedwine64.wasm"):
            shutil.copyfile(path, DESTINATION / path.name)
        shutil.copyfile(source / "license.txt", DESTINATION / "COPYING")


if __name__ == "__main__":
    main()
