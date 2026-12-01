import { profiles } from './profiles.js';

const byId = id => document.getElementById(id);
const stage = byId('stage');
const entry = byId('entry');
let files, frame, timer, launched, generation = 0;
const maxBytes = 256 * 1024 * 1024;

function status(message) {
  byId('placeholder').hidden = !message;
  byId('status').textContent = message;
}

function stop(message = 'Choose a Windows game to begin.') {
  generation++;
  frame?.remove();
  frame = null;
  clearTimeout(timer);
  byId('stop').hidden = byId('fullscreen').hidden = true;
  byId('metrics').textContent = '';
  byId('controls').textContent = '';
  status(message);
}

async function readPackage(file) {
  if (file.size > maxBytes) throw new Error('Choose a package under 256 MB.');
  if (/\.exe$/i.test(file.name)) return new Map([[file.name, await file.arrayBuffer()]]);
  const zip = await JSZip.loadAsync(await file.arrayBuffer());
  const items = Object.values(zip.files).filter(item => !item.dir);
  const result = new Map();
  let total = 0;
  for (const item of items) {
    const path = item.name;
    if (item.unsafeOriginalName && item.unsafeOriginalName !== path) throw new Error('ZIP has an unsafe path.');
    if (!path || path.includes('\\') || path.startsWith('/') || path.split('/').some(p => !p || p === '..' || p === '.')) throw new Error('ZIP has an unsafe path.');
    const bytes = await item.async('arraybuffer');
    total += bytes.byteLength;
    if (total > maxBytes) throw new Error('The extracted ZIP exceeds 256 MB.');
    result.set(path, bytes);
  }
  return result;
}

function selectPackage(bundle) {
  const executables = [...bundle.keys()].filter(path => /\.exe$/i.test(path));
  if (!executables.length) throw new Error('The package does not contain an EXE.');
  files = bundle;
  entry.replaceChildren(...executables.map(path => new Option(path, path)));
  byId('entry-label').hidden = false;
  byId('launch').hidden = false;
}

function mount(title, src) {
  frame = document.createElement('iframe');
  frame.title = title;
  frame.allow = 'autoplay; fullscreen';
  frame.src = src;
  stage.prepend(frame);
  byId('stop').hidden = byId('fullscreen').hidden = false;
  return frame;
}

async function run(bundle, path, profile) {
  stop('Preparing game files…');
  const job = generation;
  const header = new DataView(bundle.get(path));
  if (header.byteLength < 64 || header.getUint16(0, true) !== 0x5a4d) throw new Error('Choose a valid Windows EXE.');
  const offset = header.getUint32(60, true);
  if (offset + 6 > header.byteLength || header.getUint32(offset, true) !== 0x4550) throw new Error('Choose a Windows PE executable.');
  const architecture = header.getUint16(offset + 4, true);
  if (architecture === 0x8664) throw new Error('This is a 64-bit EXE. Try the Experimental graphics engine.');
  if (architecture !== 0x14c) throw new Error('This engine requires an x86 Windows EXE.');
  const slash = path.lastIndexOf('/');
  const executable = path.slice(slash + 1);
  const directory = 'project' + (slash >= 0 ? '/' + path.slice(0, slash) : '');
  const zip = new JSZip();
  const date = new Date(1980, 0, 1);
  for (const [name, bytes] of bundle) zip.file('project/' + name, bytes, { date, createFolders: false });
  const archive = await zip.generateAsync({ type: 'arraybuffer' });
  const signature = await crypto.subtle.digest('SHA-256', archive);
  const storageKey = Array.from(new Uint8Array(signature), byte => byte.toString(16).padStart(2, '0')).join('');
  if (job !== generation) return;
  launched = { zip: archive, executable, directory, storageKey, gpu: true, resolution: profile?.resolution };
  mount(profile?.title ?? 'Windows game', 'runtime/');
  byId('controls').textContent = profile?.controls ?? 'Click the game to focus it and enable audio.';
  status('Starting the Windows runtime…');
  timer = setTimeout(() => status('The game has not drawn a frame. This package may need additional Windows components.'), 90000);
}

async function runProfile(profile) {
  stop('Loading ' + profile.title + '…');
  const job = generation;
  if (profile.route) {
    const response = await fetch(profile.route + 'index.html', { method: 'HEAD' });
    if (job !== generation) return;
    if (!response.ok) throw new Error(profile.title + ' is missing. Run scripts/prepare.py to install it.');
    const session = mount(profile.title, profile.route);
    session.addEventListener('load', () => {
      if (frame !== session) return;
      status('');
      byId('metrics').textContent = profile.backend;
    }, { once: true });
    byId('controls').textContent = profile.controls;
    return;
  }
  const response = await fetch(profile.archive);
  if (!response.ok) throw new Error('Open the original Cave Story ZIP with Open ZIP or EXE.');
  const bundle = await readPackage(await response.blob());
  if (job !== generation) return;
  selectPackage(bundle);
  entry.value = profile.executable;
  await run(bundle, entry.value, profile);
}

window.addEventListener('message', event => {
  if (event.origin !== location.origin || event.source !== frame?.contentWindow) return;
  const data = event.data;
  if (!data || typeof data.type !== 'string') return;
  if (data?.type === 'ready' && launched?.zip.byteLength) frame.contentWindow.postMessage({ type: 'boot', ...launched }, location.origin, [launched.zip]);
  if (data.type === 'status') status(data.message);
  if (data.type === 'running') {
    clearTimeout(timer);
    status('');
    frame.contentWindow.focus();
  }
  if (data.type === 'error') stop(data.message);
  if (data.type === 'metrics' && data.frames) {
    byId('metrics').textContent = data.backend + '  ·  ' + data.fps + ' screen updates/s  ·  ' + data.width + ' × ' + data.height + '  ·  Audio ' + (data.peak > 0.0005 ? 'active' : 'quiet');
  }
});

for (const button of document.querySelectorAll('[data-profile]')) {
  button.onclick = () => runProfile(profiles[button.dataset.profile]).catch(error => stop(error.message));
}

byId('open-package').onclick = () => byId('package').click();
byId('package').onchange = async event => {
  const file = event.target.files[0];
  event.target.value = '';
  if (!file) return;
  try {
    stop('Reading game files…');
    const job = generation;
    const bundle = await readPackage(file);
    if (job !== generation) return;
    selectPackage(bundle);
    status('Select an executable and choose Run.');
  } catch (error) { stop(error.message); }
};
byId('launch').onclick = () => run(files, entry.value, /Doukutsu\.exe$/i.test(entry.value) ? profiles.cave : undefined).catch(error => stop(error.message));
byId('stop').onclick = () => stop();
byId('fullscreen').onclick = () => stage.requestFullscreen().then(() => frame?.contentWindow.focus()).catch(console.warn);
