import { dotnet } from './_framework/dotnet.js';

async function fetchCachedBytes(url, cacheName, onProgress) {
  let cache = null;
  try { cache = await caches.open(cacheName); } catch {}
  if (cache) {
    const hit = await cache.match(url);
    if (hit && hit.ok) {
      const buf = new Uint8Array(await hit.arrayBuffer());
      if (onProgress) onProgress(buf.byteLength, buf.byteLength);
      return buf;
    }
  }
  const resp = await fetch(url);
  if (!resp.ok) throw new Error(`HTTP ${resp.status} fetching ${url}`);
  const total = Number(resp.headers.get('content-length')) || 0;
  let buf;
  if (resp.body && onProgress) {
    const reader = resp.body.getReader();
    const chunks = [];
    let received = 0;
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      chunks.push(value);
      received += value.byteLength;
      onProgress(received, total);
    }
    buf = new Uint8Array(received);
    let offset = 0;
    for (const c of chunks) { buf.set(c, offset); offset += c.byteLength; }
  } else {
    buf = new Uint8Array(await resp.arrayBuffer());
    if (onProgress) onProgress(buf.byteLength, buf.byteLength);
  }
  if (cache) {
    try { await cache.put(url, new Response(buf, { status: 200 })); } catch {}
  }
  return buf;
}

async function fetchAssetOrManifest(url, cacheName, onProgress) {
  if (url.endsWith('.manifest.json')) {
    const resp = await fetch(url);
    if (!resp.ok) throw new Error(`HTTP ${resp.status} fetching ${url}`);
    const manifest = await resp.json();
    const base = new URL(url, location.href);
    const total = manifest.totalBytes || 0;
    const partLoaded = new Array(manifest.parts.length).fill(0);
    const report = () => {
      if (onProgress) onProgress(partLoaded.reduce((a, b) => a + b, 0), total);
    };
    const buffers = await Promise.all(manifest.parts.map((part, idx) =>
      fetchCachedBytes(new URL(part, base).href, cacheName, (loaded) => {
        partLoaded[idx] = loaded;
        report();
      })
    ));
    const joined = new Uint8Array(buffers.reduce((s, b) => s + b.byteLength, 0));
    let off = 0;
    for (const b of buffers) { joined.set(b, off); off += b.byteLength; }
    return joined;
  }
  return fetchCachedBytes(url, cacheName, onProgress);
}

function resumeOpenAL(Module) {
  try {
    const al = Module?.AL || globalThis.AL;
    if (al?.contexts) {
      for (const ctx of Object.values(al.contexts)) {
        if (ctx?.audioCtx && ctx.audioCtx.state === 'suspended') {
          ctx.audioCtx.resume().catch(() => {});
        }
      }
    }
  } catch {}
}

export async function bootMonoGame({
  canvas,
  statusEl,
  zipUrl,
  extraFiles = [],
  gameDir = '/game',
  entryAssembly,
  gameType,
  cacheName = 'dotnet-monogame-v1',
  onStatus,
  onFps,
}) {
  const setStatus = (msg) => {
    if (statusEl) statusEl.textContent = msg;
    if (onStatus) onStatus(msg);
  };

  setStatus('Starting .NET WebAssembly runtime…');
  const { getAssemblyExports, getConfig, Module } = await dotnet
    .withDiagnosticTracing(false)
    .withModuleConfig({ canvas })
    .create();

  const config = getConfig();
  const exports = await getAssemblyExports(config.mainAssemblyName);
  const host = exports.MonoGameWasmHost;

  // Mount IndexedDB persistence on Stardew/MonoGame AppData dir
  const saveDir = host.GetAppDataDir();
  const FS = Module?.FS;
  let idbfsMounted = false;
  if (FS && FS.filesystems?.IDBFS) {
    try {
      FS.mkdirTree(saveDir);
      FS.mount(FS.filesystems.IDBFS, {}, saveDir);
      await new Promise((resolve) => FS.syncfs(true, (err) => {
        if (err) console.warn('[main.js] IDBFS load warn:', err);
        resolve();
      }));
      idbfsMounted = true;
      console.log('[main.js] Mounted IDBFS at', saveDir);
    } catch (e) {
      console.warn('[main.js] IDBFS mount skipped:', e);
    }
  }

  const fmtMB = (b) => `${(b / (1024 * 1024)).toFixed(1)} MB`;
  setStatus('Downloading game assets…');
  const zipBytes = await fetchAssetOrManifest(zipUrl, cacheName, (loaded, total) => {
    setStatus(total > 0
      ? `Downloading game assets… ${fmtMB(loaded)} / ${fmtMB(total)}`
      : `Downloading game assets… ${fmtMB(loaded)}`);
  });

  setStatus('Unpacking game assets…');
  const count = host.ExtractZip(zipBytes, gameDir);
  console.log(`[main.js] Extracted ${count} files into ${gameDir}`);

  for (const extra of extraFiles) {
    const label = extra.label || extra.destPath;
    setStatus(`Downloading ${label}…`);
    let bytes = await fetchAssetOrManifest(extra.url, cacheName, (loaded, total) => {
      setStatus(total > 0
        ? `Downloading ${label}… ${fmtMB(loaded)} / ${fmtMB(total)}`
        : `Downloading ${label}… ${fmtMB(loaded)}`);
    });
    if (extra.gzip) {
      setStatus(`Decompressing ${label}…`);
      const buf = await new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'))).arrayBuffer();
      bytes = new Uint8Array(buf);
    }
    host.WriteFile(extra.destPath, bytes);
    console.log(`[main.js] Wrote ${extra.destPath} (${bytes.byteLength} bytes)`);
  }

  setStatus('Launching game…');
  const res = host.StartGame(gameDir, entryAssembly, gameType);
  console.log('[main.js] StartGame ->', res);
  if (res !== 'OK') {
    setStatus(res);
    throw new Error(res);
  }

  // Sync initial backing buffer size so UI fits cleanly
  host.Resize(canvas.width, canvas.height);

  // Prevent context menu so right-click works in-game
  canvas.addEventListener('contextmenu', (e) => e.preventDefault());

  // Unlock WebAudio/OpenAL on first user interaction
  const unlock = () => resumeOpenAL(Module);
  window.addEventListener('pointerdown', unlock, { passive: true });
  window.addEventListener('keydown', unlock, { passive: true });

  // Forward text input to MonoGame/Stardew KeyboardDispatcher
  window.addEventListener('keydown', (e) => {
    if (e.ctrlKey || e.metaKey || e.altKey) return;
    if (e.key === 'Backspace') { host.SendTextChar(8); return; }
    if (e.key === 'Tab') { host.SendTextChar(9); return; }
    if (e.key === 'Enter') { host.SendTextChar(13); return; }
    if (e.key.length === 1) {
      host.SendTextChar(e.key.charCodeAt(0));
    }
  });

  // Periodic + unload IndexedDB save sync
  const syncSaves = () => {
    if (!idbfsMounted || !FS) return;
    FS.syncfs(false, (err) => {
      if (err) console.warn('[main.js] IDBFS save warn:', err);
    });
  };
  const syncTimer = setInterval(syncSaves, 10000);
  window.addEventListener('beforeunload', syncSaves);
  document.addEventListener('visibilitychange', () => {
    if (document.visibilityState === 'hidden') syncSaves();
  });

  setStatus('Running');
  let frames = 0;
  let last = performance.now();
  let stopped = false;
  let desiredW = canvas.width;
  let desiredH = canvas.height;
  function loop() {
    if (stopped) return;
    host.TickFrame();
    frames++;
    const now = performance.now();
    if (now - last >= 1000) {
      const fps = frames * 1000 / (now - last);
      console.log(`[main.js] FPS: ${fps.toFixed(1)}`);
      if (onFps) onFps(fps);
      // Games may reset their own back buffer (e.g. from saved options); re-apply the host size.
      host.Resize(desiredW, desiredH);
      frames = 0;
      last = now;
    }
    requestAnimationFrame(loop);
  }
  requestAnimationFrame(loop);

  return {
    resize(width, height) {
      const w = Math.max(320, Math.round(width));
      const h = Math.max(240, Math.round(height));
      desiredW = w;
      desiredH = h;
      canvas.width = w;
      canvas.height = h;
      host.Resize(w, h);
    },
    syncSaves,
    stop() {
      stopped = true;
      clearInterval(syncTimer);
      syncSaves();
    },
  };
}
