# Geometry Dash browser port status

## Verified

- The supplied x64 Windows build draws its original loading screen and main menu in Chromium without custom flags. Use the Boxedwine64 path in the README.
- The framebuffer shim and Emscripten WebGL 2 shader fix are in the toolkit. A guest shader using `fwidth` failed before the change and compiled afterward.
- The toolkit folder picker booted the supplied build from local files. The static staging command succeeded with the optional runtime.
- Stereo audio opened in the test, with silence measured at the Web Audio destination. Gameplay, jumps, audible audio, and FPS still need verification.

## In progress

- A rebuilt Boxedwine64 trial routes X11 input to the mapped OpenGL drawable. It reached the original notice, but clicking OK left the notice open. A runtime trace confirmed Chromium sent both the click and an Enter keypress to the X11 bridge. The target window only selected ExposureMask, so an updated experiment follows its parent chain looking for a window that selected the input event.
- The user authorized dismissing the first-run terms dialog in the temporary offline test. Reaching the dialog confirms graphics but does not confirm input.
- The Geometry Dash library is maintained in the private repository with a static GitHub Pages workflow for `games.cloudwaddie.com`. The hosted build uses the same runtime launcher and supplies a same-origin archive in the engine's existing chunked format. The public toolkit has no game archives.

## Resume locally

The public repo contains source, patches, and setup instructions. The supplied game package and its dependencies are local under `/workspace/work/geometry-dash-with-crt`. The Chromium test driver is `/workspace/work/boxed64-play-input.cjs`, with output in `/workspace/work/geometry-input-fix.log`. Use one game browser at a time to avoid exhausting the Cloud VM's memory. Start the toolkit with a static server, bind it to loopback, and check the runner returns HTTP 200 before launching Chromium. The previous port 3000 server returned empty responses after the VM resumed. The latest retry uses port 3012. The startup smoke test in `tests/boxedwine64.cjs` accepts `TOOLKIT_TEST_FOLDER`, `TOOLKIT_TEST_EXE`, and the same browser and URL overrides as the main launcher test. If the input fix succeeds, verify actual level entry, a keyboard and mouse jump, audible game samples, and active-play frame rate. Keep the game files out of the public toolkit repo.
