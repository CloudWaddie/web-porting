# Geometry Dash browser port status

## Verified

- The supplied x64 Windows build draws its original loading screen and main menu in Chromium without custom flags. Use the Boxedwine64 path in the README.
- The framebuffer shim and Emscripten WebGL 2 shader fix are in the toolkit. A guest shader using `fwidth` failed before the change and compiled afterward.
- The toolkit folder picker booted the supplied build from local files. The static staging command succeeded with the optional runtime.
- Stereo audio opened in the test, with silence measured at the Web Audio destination. Gameplay, jumps, audible audio, and FPS still need verification.

## In progress

- A rebuilt Boxedwine64 trial routes X11 input to the mapped OpenGL drawable. The [experiment patch](advanced/boxedwine64-input-experiment.patch) applies to the pinned Boxedwine64 checkout before building. It compiled and reached the original notice on retry. A mouse click on OK left the notice open, so selecting the drawable alone did not fix input. The next runtime build logs the X11 destination for button and key events.
- The user authorized dismissing the first-run terms dialog in the temporary offline test. Reaching the dialog confirms graphics but does not confirm input.
- The Geometry Dash library is intended for `CloudWaddie/private-games` with `games.cloudwaddie.com`, after gameplay is confirmed. The repository is private and Pages is now enabled. GitHub's Pages API still denies the current integration access to its settings. Access-controlled GitHub Pages requires an Enterprise Cloud organization, so the personal repo's privacy does not protect deployed binaries.

## Resume locally

The public repo contains source, patches, and setup instructions. The supplied game package and its dependencies are local under `/workspace/work/geometry-dash-with-crt`. The Chromium test driver is `/workspace/work/boxed64-play-input.cjs`, with output in `/workspace/work/geometry-input-fix.log`. Use one game browser at a time to avoid exhausting the Cloud VM's memory. Start the toolkit with a static server, bind it to loopback, and check the runner returns HTTP 200 before launching Chromium. The previous port 3000 server returned empty responses after the VM resumed. The latest retry uses port 3012. The startup smoke test in `tests/boxedwine64.cjs` accepts `TOOLKIT_TEST_FOLDER`, `TOOLKIT_TEST_EXE`, and the same browser and URL overrides as the main launcher test. If the input fix succeeds, verify actual level entry, a keyboard and mouse jump, audible game samples, and active-play frame rate. Keep the game files out of the public toolkit repo.
