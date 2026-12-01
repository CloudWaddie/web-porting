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

## Static hosting and source

The toolkit can be served under a repository subpath on GitHub Pages. Prepare the assets before publishing your static tree. Run `python3 scripts/stage-site.py /path/to/new-site-directory` to produce the deployable directory. Use `--with-experimental` for the optional WebWindows runner. The local Cave Story archive is only included when you pass `--with-cave`. `.nojekyll` preserves native bundle paths and the project uses relative URLs. Running Python is only necessary when preparing assets or when using Python's local static file server. Deployment requires no application server.

Generated runtime and game downloads are ignored by Git. The Cave Story download is for local testing. Publish only third-party assets that you have permission to distribute, and provide corresponding source where required. Store WebWindows on the same origin as the isolation service worker if using that backend. See [third-party sources](THIRD_PARTY.md) for the pinned inputs.

See [browser verification](VERIFICATION.md) for the tested gameplay and performance.
