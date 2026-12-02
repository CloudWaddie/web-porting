# Win32 Web Toolkit

Run original Windows binaries and browser-targeted builds on a static website. Game execution, graphics, input, audio, and file storage run on the player's machine. The host serves HTML, JavaScript, WebAssembly, and data as ordinary static files.

## Start locally

With Python 3.11 or later:

```sh
python3 scripts/prepare.py --cave
python3 -m http.server 3000
```

Open `http://localhost:3000`. Select **Play Cave Story**, **Mindustry**, or **OpenTTD**. Click inside the game for keyboard focus and audio. The launcher's **Open ZIP or EXE** accepts a local x86 executable or ZIP. Include companion files in the archive and select the executable when it contains more than one. Keep the directory structure intact. The import limit is 256 MiB.

Cave Story is Studio Pixel’s unmodified Japanese Windows release. The launcher runs `Doukutsu.exe` through Wine, sets a Japanese locale and installs a Japanese font for the guest, and routes DirectDraw frames from the guest to the browser. The game’s own data and code are used throughout. You can also download the original ZIP from Studio Pixel and open it in the launcher.

## Backends

- **`.NET 8 WebAssembly + MonoGame`** (`engines/dotnet-monogame/`) executes unmodified .NET / MonoGame desktop games (such as Stardew Valley) natively in the browser at 60 FPS with no x86 emulation. A thin C#/.NET 8 Wasm host loads the game's managed assemblies dynamically alongside a native Emscripten C shim (`native/monogame_wasm_shim.c`, `native/lz4_mini.c`) providing SDL2, OpenGL-to-WebGL2 (including `glGetTexImage` FBO readback and GLSL ES 3.00 shader translation), single-threaded OpenAL-to-WebAudio, `dlopen`/`dlsym` symbol routing, LZ4 decompression, SkiaSharp WebAssembly, IndexedDB save persistence (`IDBFS`), chunked Cache Storage asset loading, and native-resolution fullscreen resizing.
- **Boxedwine 26R1 and Wine 11** execute 32-bit Windows games. The single-threaded WebAssembly build works with ordinary static hosting. For compatible browsers, the presenter uploads each frame to a reusable WebGPU texture and submits at most one frame for each browser animation tick. Otherwise the SDL framebuffer is shown directly through Canvas 2D. Win32 drawing and x86 execution stay on the CPU. The FPS indicator counts guest framebuffer updates.
- **Browser builds** use the existing game engine's web target. The Mindustry profile uses Mindustry 159.7 compiled with TeaVM and the Arc WebGL backend. The OpenTTD profile uses OpenTTD 15.3 compiled with Emscripten, OpenGFX, OpenSFX, and OpenMSX. The launcher hosts either as a local static frame. These profiles exercise browser-build packaging. They do not put Windows binaries through the Win32 engine.
- **WebWindows** is the optional experimental backend for x64 executables and for 32-bit graphics APIs the Boxedwine build lacks. It translates x86/x64 code to WebAssembly. The current release has a 32-bit OpenGL-to-WebGL 2 bridge and a 32-bit Direct3D 8/9-to-WebGPU bridge. The x64 path supports Windows windows and software drawing. Its OpenGL, Direct3D, multithreading, and audio paths are incomplete. Successful rendering in one backend does not establish compatibility with another game.

A new browser build only needs a static directory and an entry point in `profiles.js`. For a Windows binary, start with its PE architecture, dependent DLLs, and graphics API. On a compatibility failure, collect the guest log and diagnose the first missing import, instruction, or driver before changing the game package.

## Optional WebWindows setup

The helper fetches the published artifacts only when they match the source revision below. The patch adds three SSE3 shuffle instructions and uses an iterative emitter for unusually large functions. It supplies Wine's random bytes from Web Crypto and keeps the graphics worker running when worker animation callbacks are unavailable. These changes apply to all guest programs.

```sh
git clone https://github.com/Glavin001/WebWindows.git /tmp/win32-web-upstream
git -C /tmp/win32-web-upstream checkout 5c845c1b45659cfb5ed00a0da5d3870025c022f3
python3 scripts/fetch-webwindows.py engines/webwindows /tmp/win32-web-upstream
git -C /tmp/win32-web-upstream apply "$PWD/advanced/webwindows.patch"
cp /tmp/win32-web-upstream/runtime/wine/d3d-worker.mjs \
   /tmp/win32-web-upstream/runtime/wine/syscalls.mjs engines/webwindows/runtime/wine/
(cd /tmp/win32-web-upstream && cargo build --locked -p wwt-wasm --target wasm32-unknown-unknown --profile release-wasm)
cp /tmp/win32-web-upstream/target/wasm32-unknown-unknown/release-wasm/wwt_wasm.wasm \
  engines/webwindows/target/wasm32-unknown-unknown/release-wasm/
```

Use stable Rust with the `wasm32-unknown-unknown` target to build that patch. **Experimental graphics** opens the WebWindows interface. It enables cross-origin isolation with a same-origin service worker, including on a static host. No browser launch flags are part of setup. WebGPU acceleration needs a browser and device offering a WebGPU adapter.

To try A.W.O.L., use the [developer's Windows download](https://shotsparkstudios.itch.io/awol), extract it, and select the folder and `awol.exe` in the experimental runner. The tested arguments were `-nosetup -cachesize 65536`. The current x64 backend uses software graphics and has no working audio driver.

The tested Geometry Dash executable is x64 and imports OpenGL, FMOD, and the Steam API. The patched compiler can translate that executable. Running it through to gameplay still requires x64 thread scheduling, OpenGL, and audio support. Hollow Knight's PC build requires x64 and DirectX 10 and has yet to be tested.

## Building the `.NET 8 Wasm + MonoGame` engine

Install the .NET 8 SDK and the `wasm-tools` workload, then run:

```sh
dotnet workload install wasm-tools
bash engines/dotnet-monogame/build.sh /path/to/output
```

The build writes `_framework/` and `main.js` into `/path/to/output/wwwroot/`. Import `bootMonoGame` from `main.js` and pass a `<canvas>`, a game archive URL (or chunked `.manifest.json`), optional `extraFiles`, entry assembly name, and `Game` type name. Saves written to `Environment.SpecialFolder.ApplicationData` persist automatically via Emscripten `IDBFS`.

## Optional Boxedwine64 setup

Boxedwine64 uses Wine and a WebGL 2 bridge for x64 Windows applications. Its CPU interpreter makes startup and gameplay performance dependent on the application and device. Use it for local tests with the Windows program’s resources and installed runtime DLLs. The launcher reads the chosen folder in the browser.

On x86-64 Linux, install Emscripten 6.0.0, GNU Make, GNU patch, and GCC. In an Emscripten-enabled shell, run these commands from the toolkit root.

```sh
git clone https://github.com/andrewnakas/Boxedwine64.git /tmp/win32-toolkit-boxedwine64
git -C /tmp/win32-toolkit-boxedwine64 checkout 58ecb0fffdd11e05bb62e7f0e80dd1af7c6402a4
patch --forward -p1 -d "$EMSDK/upstream/emscripten" < advanced/emscripten-webgl-derivatives.patch
make -C /tmp/win32-toolkit-boxedwine64/project/emscripten wasm64-mt
python3 scripts/prepare-boxedwine64.py /tmp/win32-toolkit-boxedwine64
```

The shader patch limits the standard derivatives extension to WebGL 1. The preparation script builds the guest framebuffer shim and fetches the verified Wine runtime files. The first launch loads about 230 MiB of engine files. Choose **Boxedwine64** on the toolkit home page and select the extracted Windows game folder. Include any required Visual C++ runtime DLLs from your Windows installation or Microsoft’s redistributable.

## Static hosting and source

The toolkit can be served under a repository subpath on GitHub Pages. Prepare the assets before publishing your static tree. Run `python3 scripts/stage-site.py /path/to/new-site-directory` to produce the deployable directory. Use `--with-experimental` for WebWindows or `--with-boxedwine64` for Boxedwine64. The local Cave Story archive is only included when you pass `--with-cave`. `.nojekyll` preserves native bundle paths and the project uses relative URLs. Running Python is only necessary when preparing assets or when using Python's local static file server. Deployment requires no application server.

Generated runtime and game downloads are ignored by Git. The Cave Story download is for local testing. Publish only third-party assets that you have permission to distribute, and provide corresponding source where required. Store WebWindows on the same origin as the isolation service worker if using that backend. See [third-party sources](THIRD_PARTY.md) for the pinned inputs.

See [browser verification](VERIFICATION.md) for the tested gameplay and performance.
