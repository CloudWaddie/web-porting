# Session Status Handoff (`EVAC`)

## Current Goal & User Requirements
- **Primary target:** Optimize **Geometry Dash** (Boxedwine64 x86-64 → WebAssembly) with **zero visual quality loss** to **50 FPS first**, then evaluate **60 FPS** and continue if reachable.
- **Secondary goals:**
  1. Speed up initial loading screen / boot time.
  2. Make Geometry Dash launch at the user's actual screen aspect ratio (widescreen, e.g. 16:9) so it fills the screen with no black bars (GD supports widescreen at startup; it only clips if resized mid-run).
- **Workflow preference:** Push commits directly to `main` in both `CloudWaddie/web-porting` and `CloudWaddie/private-games` (no PRs). Always pin the new `web-porting` commit SHA in `private-games/.github/workflows/pages.yml`.

---

## What We Did

### 1. Multi-Game Library, Stardew Valley, & UI (Deployed & Live)
- Built reusable `.NET 8 Wasm + MonoGame` engine in `web-porting/engines/dotnet-monogame/` (SDL2/WebGL2/OpenAL-to-WebAudio/LZ4/IDBFS shims, native window-resize backing buffer, chunked gzip asset loading).
- Ported **Stardew Valley** and redesigned `games.cloudwaddie.com` (`private-games`) into a Netflix-style on-demand library picker with card-to-fullscreen morph animation, full-page game screens, auto-hiding top FPS/menu pill, fullscreen, save sync, and restart.
- Fixed Geometry Dash input (`mousemove` coalescing + X11 mouse/keyboard routing), audible OSS/SDL WebAudio, direct zero-copy WebGL2 presentation (`glBlitFramebuffer` to `#gl64canvas`), and `isolation.js` service worker edge cases.

### 2. Lossless Boxedwine64 Optimizations — Hit **30.43–30.54 FPS** on No-GPU VM
Measured in headless Chromium (software SwiftShader, no hardware GPU) via `/home/ubuntu/repos/.stardew-bench/bench_perf.cjs`:

| Stage | Boot to Menu | Stereo Madness FPS | Emulated CPU | CPU ms/frame | GL Wait (SwiftShader) | Block Coverage |
|---|---|---|---|---|---|---|
| Original | 306 s | ~1 FPS | ~25 MIPS | ~460 ms | — | — |
| Pass 1 (`43902c6`) | 196 s | 4–6 FPS | ~28 MIPS | ~200 ms | — | — |
| Pass 2 (`2ea2733`) | 110–120 s | 18.6–21.1 FPS | ~58.5 MIPS | ~33–42 ms | 12–19 ms | 90.0% |
| **Current (`advanced/boxedwine64-runtime.patch`)** | **85–90 s** | **29.83–30.54 FPS** | **~69–72 MIPS** | **21.4–22.8 ms** | **10.1–12.1 ms** | **98.9–99.1%** |

**Validated changes included in `advanced/boxedwine64-runtime.patch` (active by default):**
- **Exact per-page `K64Page::hasBlocks`** (`kmemory64.h`/`.cpp`): eliminated 16.5M hash-collision slow writes and all block-cache epoch churn (`wGen: 0`, `epochs: 0`).
- **Per-CPU 256-entry fast read/write page TLB** (`cpu64.h`/`.cpp`, `KMemory64::lookupFastPage`): bypasses `KMemory64` locks/checks on fast-path hits; `fastWriteTlb` never caches code pages or debug-hooked pages.
- **4-way set-associative 64K-slot block cache with 64-bit Fibonacci hashing** (`cpu64.cpp`): cut per-6s block rebuilds from `15,622` → `715`.
- **Higher block coverage (`90%` → `99.1%`)**: allow 1-instruction blocks (`b.n == 0` instead of `< 2`); added 16-bit (`0x66`) `MOV`/`ALU`/`TEST`, `F7` `MUL`/`IMUL`/`DIV`/`IDIV` (with full div-by-zero/overflow bailout to `step()`), `CVTDQ2PS`/`CVTPS2DQ`/`CVTTPS2DQ`, `CVTPS2PD`/`CVTPD2PS`, `LFENCE`/`MFENCE`/`SFENCE`.
- **Faster `execBlock` + Wasm SIMD128**: packed `BRecipe`/`BRec`, eliminated per-instruction `localRip += rec.len` using `offFromStart`/`b.endRip`, added specialized `BK_MOV_R_MEM32/64`, `BK_MOV_MEM32/64_R`, `BK_ALU_R_R_NF`, `BK_ALU_R_IMM_NF`, and Wasm SIMD128 for `PCMPEQ*`, `PMOVMSKB`, and `ADDPS`/`SUBPS`/`MULPS`/`DIVPS`/`MINPS`/`MAXPS`.
- **GL bridge (`gl64bridge.cpp`)**: pipelined 2-frame async `glXSwapBuffers`, coalesced interleaved client VBO uploads (`glBufferSubData`), tracked scissor/FBO state, `alpha=false`, `EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE` (`glExecMs = 0.2 ms/frame`).
- **Build flags (`makefile`)**: `-O3 -msimd128 -mtail-call -sALLOW_TABLE_GROWTH=1`, exported `wasmMemory` + `wasmTable`.

---

## What We Are Currently Doing (WIP)
- **x86-64 → WebAssembly Multi-Block Trace JIT (`source/emulation/cpu/wasmjit64.cpp`)**:
  - Included in `advanced/boxedwine64-runtime.patch` but **guarded behind `#ifdef BOXEDWINE_WASM_JIT`** so the deployed build stays at the verified 30.5 FPS baseline until the JIT is finished and fuzzed.
  - Architecture: compiles hot connected `BBlock` traces (up to 24 blocks / 256 `BRec`s) into a `WebAssembly.Module` sharing `wasmMemory` + direct Wasm imports (`r8..r64`, `w8..w64`, `fb` single-rec fallback), installs `exports.run` into the worker's `wasmTable`, and invokes it directly from `CPU64::runBlockChain` via `bp->jitFn(this)` (`call_indirect`, zero JS boundary crossing).
  - **Progress so far:**
    - Compiles cleanly in Emscripten and validates/runs in V8 (`new WebAssembly.Module` + `WebAssembly.Instance` succeeded with shared memory & `wasmTable`).
    - Fixed two early bugs (`BK_PUSH` stack leak via `localTee`, and `BK_MOV_R_IMM`/`BK_PUSH`/`BK_POP` using `rec.mr.rmIndex` instead of `rec.sub`).
    - Booted Geometry Dash all the way to the main menu (~95 s) on the first run.
    - **Just fixed (untested due to EVAC):** switched `HEAPU8.slice(...)` to `new Uint8Array(wasmMemory.buffer, bytesPtr >>> 0, bytesLen >>> 0).slice()` to fix the stale `HEAPU8` view after `ALLOW_MEMORY_GROWTH` (which caused `expected magic word 00 61 73 6d` at 113 s).
    - **Why Pass 1 JIT was slower than expected (~51 MIPS vs 69 MIPS):** Pass 1 still routed `CMP`, `TEST`, and flag-setting `ALU` (~20–30% of all instructions!) through `IMP_FB` (`jitExecRecFallback`, which calls back into C++ `execBlock`), AND did not yet cache hot GPRs / `rflags` in Wasm locals.

---

## What We Plan Next (Concrete Steps for Next Agent Session)

### Step 1 — Finish & Supercharge `WasmJit64` (Target: 200–400+ MIPS → 50–60 FPS)
1. Enable `-DBOXEDWINE_WASM_JIT` in `/home/ubuntu/repos/.geometry-bench/upstream/project/emscripten/makefile` and verify the `new Uint8Array(wasmMemory.buffer, ...)` fix eliminates all `[WasmJit64] compile failed` errors.
2. **Inline flag-setting ALU, `CMP`, `TEST`, `INC`/`DEC`, `SHL`/`SHR`/`SAR`, `UCOMISS`/`UCOMISD`, `CMOV`, `SETCC`, `MOV128_LD/ST`, `CVT*`** directly in `wasmjit64.cpp` so hot traces make **ZERO** `IMP_FB` calls!
   - Especially **fuse `CMP`/`TEST` + `BK_JCC8`** when adjacent: compare operands directly in Wasm (`i32.eq`/`lt_s`/`gt_u` etc.) without even materializing `rflags` when flags are dead at the branch!
3. **Cache `rflags` and `RSP` (and hot GPRs) in Wasm locals** across a trace, writing back only on exit or `IMP_FB` call.
4. **Trace chaining / larger traces:** raise trace limit / follow hot loops cleanly, and link trace exits or compile into larger superblocks so Cocos2d-x physics/render loops stay inside V8 TurboFan machine code for thousands of instructions.
5. **Run differential correctness tests:** run `CPU64::blockFuzz` (and verify both block executor and Wasm JIT against `CPU64::step()`), plus verify Stereo Madness screenshot + audio + input in Chromium.
6. **Check SwiftShader vs real-GPU bottleneck:** once `cpuMs` is `< 10 ms/frame`, verify FPS in `bench_perf.cjs` (and check if `glBlitFramebuffer` / `g_emFbo` can be bypassed or optimized when `directPresent == 1` if SwiftShader wait still caps VM FPS below 50).
7. Once **50 FPS** is hit, evaluate whether **60 FPS** is reachable and push to 60 if so.

### Step 2 — Widescreen / Screen-Size Startup for Geometry Dash
- Update `private-games/play/geometry-dash/launch.js` + Boxedwine64 startup args / seeded `CCGameManager.dat` so GD launches at the user's viewport aspect ratio (e.g. 16:9 like `1280×720` or matching `window.innerWidth / window.innerHeight`) instead of hardcoded `1024×768`, eliminating black bars without mid-run clipping.

### Step 3 — Deploy
- Regenerate `/home/ubuntu/repos/web-porting/advanced/boxedwine64-runtime.patch`, push to `web-porting/main`, pin the SHA in `private-games/.github/workflows/pages.yml`, push to `private-games/main`, and verify the GitHub Pages deploy succeeds.

---

## Local Dev / Benchmark Quick Reference
- **Emscripten SDK:** `source /home/ubuntu/repos/.geometry-bench/emsdk/emsdk_env.sh` (also puts `node` on PATH)
- **Boxedwine64 upstream checkout:** `/home/ubuntu/repos/.geometry-bench/upstream`
- **Build command:** `cd /home/ubuntu/repos/.geometry-bench/upstream/project/emscripten && make -j$(nproc) wasm64-mt`
- **Stage & benchmark:**
  ```bash
  cp Build/Wasm64Mt/boxedwine64.js Build/Wasm64Mt/boxedwine64.wasm /tmp/stage-test/engines/boxedwine64/runtime/
  node /home/ubuntu/repos/.stardew-bench/bench_perf.cjs
  ```
- **Repos:** `/home/ubuntu/repos/web-porting` (`main`), `/home/ubuntu/repos/private-games` (`main`)
