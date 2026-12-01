import { createPresenter } from './presenter.js';

const source = document.querySelector('#canvas');
const target = document.querySelector('#gpu');
const stats = { backend: 'Canvas 2D', frames: 0, times: [], audioPeak: 0, audioSamples: 0 };
window.runtimeStats = stats;
const send = (type, values = {}) => parent.postMessage({ type, ...values }, location.origin);

for (const id of ['startbtn', 'sound-checkbox', 'inline-runbtn', 'inline']) {
  const el = document.createElement('div');
  el.id = id;
  el.hidden = true;
  document.body.append(el);
}

const audioMeters = new Map();
const NativeAudioContext = window.AudioContext ?? window.webkitAudioContext;
let earlyAudioContext;

function meterAudio(context) {
  const analyser = context.createAnalyser();
  analyser.fftSize = 1024;
  audioMeters.set(context, { analyser, samples: new Float32Array(analyser.fftSize) });
}

function unlockAudio() {
  if (NativeAudioContext && !audioMeters.size) {
    earlyAudioContext = new NativeAudioContext();
    meterAudio(earlyAudioContext);
  }
  for (const context of audioMeters.keys()) {
    if (context.state === 'suspended') context.resume().catch(console.warn);
  }
}

if (NativeAudioContext) {
  window.AudioContext = class extends NativeAudioContext {
    constructor(...args) {
      // The first canvas click can arrive before the game starts its audio driver.
      if (earlyAudioContext && args.length === 0) {
        const context = earlyAudioContext;
        earlyAudioContext = null;
        return context;
      }
      super(...args);
      meterAudio(this);
    }
  };
  const nativeConnect = AudioNode.prototype.connect;
  AudioNode.prototype.connect = function (destination, ...args) {
    const meter = audioMeters.get(this.context);
    if (meter && destination === this.context.destination) nativeConnect.call(this, meter.analyser);
    return nativeConnect.call(this, destination, ...args);
  };
}

let audioTimer;
function monitor() {
  audioTimer = setInterval(() => {
    let peak = 0;
    for (const [context, { analyser, samples }] of audioMeters) {
      if (context.state !== 'running') continue;
      analyser.getFloatTimeDomainData(samples);
      stats.audioSamples++;
      for (const sample of samples) peak = Math.max(peak, Math.abs(sample));
    }
    stats.audioPeak = Math.max(stats.audioPeak, peak);
    const now = performance.now();
    stats.times = stats.times.filter(time => time > now - 2000);
    send('metrics', { frames: stats.frames, fps: Math.round(stats.times.length / 2), peak,
      backend: stats.backend, width: source.width, height: source.height });
  }, 150);
}
window.addEventListener('pagehide', () => clearInterval(audioTimer), { once: true });
window.addEventListener('pointerdown', () => {
  source.focus();
  unlockAudio();
});
window.addEventListener('keydown', event => {
  if (['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight', 'Space'].includes(event.code)) event.preventDefault();
  unlockAudio();
});

const ctx = source.getContext('2d');
let present, aspectRatio;
const put = ctx.putImageData.bind(ctx);
ctx.putImageData = function (image, ...args) {
  const ratio = source.width / source.height;
  if (ratio !== aspectRatio) {
    document.body.style.setProperty('--ratio', ratio);
    aspectRatio = ratio;
  }
  stats.frames++;
  stats.times.push(performance.now());
  if (stats.frames === 1) send('running');
  if (present && args[0] === 0 && args[1] === 0 && image.width === source.width && image.height === source.height) {
    present(image);
  } else {
    put(image, ...args);
  }
};

async function start({ zip, executable, directory, storageKey, gpu, resolution }) {
  if (gpu) {
    let timeout;
    try {
      present = await Promise.race([
        createPresenter(target, () => {
          present = undefined;
          target.hidden = true;
          source.style.opacity = '';
          stats.backend = 'Canvas 2D';
        }),
        new Promise((_, reject) => { timeout = setTimeout(() => reject(new Error('WebGPU timed out')), 2500); })
      ]);
      stats.backend = 'WebGPU';
      target.hidden = false;
      target.style.pointerEvents = 'none';
      source.style.opacity = '0';
    } catch (error) {
      console.info('Canvas 2D fallback:', error.message);
    } finally {
      clearTimeout(timeout);
    }
  }

  Config.urlParams = 'app=project&root=wine11&auto=true&sound=true' +
    (resolution ? '&resolution=' + resolution + '&overlay=locale-ja' : '');
  Config.WorkingDir = DEFAULT_APP_DIRECTORY + '/' + directory;
  ROOT = '/win32-toolkit-' + storageKey;
  Config.storageMode = STORAGE_INDEXED_DB;
  Config.persist_d_drive = false;
  getExecutable = () => executable;
  const runtimeArgs = getEmulatorParams;
  getEmulatorParams = () => {
    const args = runtimeArgs();
    if (resolution) args.splice(args.length - 2, 0, '-env', 'LANG=ja_JP.UTF-8');
    return args;
  };
  buildAppFileSystem = callback => {
    createFile('/', Config.appZipFile, new Uint8Array(zip));
    callback();
  };
  Module.setStatus = message => { if (message) send('status', { message }); };
  Module.locateFile = path => path;
  Module.printErr = message => console.warn(message);
  Module.onAbort = message => send('error', { message: 'The Windows runtime stopped: ' + message });
  const script = document.createElement('script');
  script.src = 'boxedwine.js';
  script.onerror = () => send('error', { message: 'Could not load the Win32 engine' });
  document.body.append(script);
  monitor();
}

function onBoot(event) {
  if (event.origin !== location.origin || event.source !== parent || event.data?.type !== 'boot') return;
  removeEventListener('message', onBoot);
  start(event.data).catch(error => send('error', { message: error.message }));
}
addEventListener('message', onBoot);
send('ready');
