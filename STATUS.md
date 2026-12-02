# Geometry Dash browser port status

## Verified

- The supplied x64 Windows build draws its original loading screen and main menu in Chromium without custom flags. Use the Boxedwine64 path in the README.
- The framebuffer shim and Emscripten WebGL 2 shader fix are in the toolkit. A guest shader using `fwidth` failed before the change and compiled afterward.
- The toolkit folder picker booted the supplied build from local files. The staged Geometry Dash library also served the engine and all four game archive parts to a fresh Chromium tab. The original executable drew its loading screen before the tab received any user activation.
- Stereo audio opened in the test, with silence measured at the Web Audio destination. Gameplay, jumps, audible audio, and FPS still need verification.

## Crash diagnosis

- Root cause found: the custom guest `libGL.so.1` shim shipped in `toolkit-gl-shim.zip` was compiled with AVX instructions. Boxedwine64's x64 CPU does not implement AVX, so the first successful `glXGetProcAddressARB` lookup executed `vpxor` and faulted before the first OpenGL draw.
- Local diagnosis captured the exact fault at `glXGetProcAddressARB+0x77`: bytes `c5 f9 ef c0` (`vpxor %xmm0,%xmm0,%xmm0`). The shim contained 150 copies of that instruction because host GCC auto-vectorized its zeroing prologues for the wrong guest ISA.
- The shim is now compiled for baseline x86-64 with AVX disabled. A patched local mirror of the published engine reached the first OpenGL draw (`glDrawElements`) with no unimplemented opcode, worker exception, or page crash.
- Earlier memory measurements remain relevant as memory-use observations, but they are no longer the primary startup-crash hypothesis.

## Remaining work

- The startup crash caused by AVX instructions in the guest GL shim is fixed in the build script. Continue watching for any separate memory-related failure after this fix reaches the hosted deployment.

- A rebuilt Boxedwine64 trial routes X11 input to the mapped OpenGL drawable. It reached the original notice, but clicking OK left the notice open. A runtime trace confirmed Chromium sent both the click and an Enter keypress to the X11 bridge. The target window only selected ExposureMask. The parent chain leads to an input-selecting window owned by a separate X connection. The [cross-connection routing experiment](advanced/boxedwine64-input-routing.patch) is a replacement for the earlier drawable-only experiment. It compiled and an offline browser test delivered mouse presses and keyboard events to that input-selecting connection. The notice stayed open and the Web Audio tap measured silence after input.
- The user authorized dismissing the first-run terms dialog in the temporary offline test. Reaching the dialog confirms graphics but does not confirm input.
- The Geometry Dash library is maintained in the private repository with a static GitHub Pages workflow for `games.cloudwaddie.com`. The hosted build uses the same runtime launcher and supplies a same-origin archive in the engine's existing chunked format. The public toolkit has no game archives.

## Resume locally

The public repo contains source, patches, and setup instructions. The supplied game package and its dependencies are local under `/workspace/work/geometry-dash-with-crt`. The hosted auto-launch test driver is `/workspace/work/private-games-autolaunch.cjs`, with output in `/workspace/work/private-games-autolaunch.log`. It checks the served game parts and original executable's first OpenGL draw without browser input before allowing interaction. Use one game browser at a time to avoid exhausting the Cloud VM's memory. Start the toolkit with a static server, bind it to loopback, and check the runner returns HTTP 200 before launching Chromium. The previous port 3000 server returned empty responses after the VM resumed. The latest retry uses port 3012. The startup smoke test in `tests/boxedwine64.cjs` accepts `TOOLKIT_TEST_FOLDER`, `TOOLKIT_TEST_EXE`, and the same browser and URL overrides as the main launcher test. If the input fix succeeds, verify actual level entry, a keyboard and mouse jump, audible game samples, and active-play frame rate. Keep the game files out of the public toolkit repo.
