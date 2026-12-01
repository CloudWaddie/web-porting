const folder = document.querySelector('#folder');
const entry = document.querySelector('#entry');
const form = document.querySelector('#launch-form');
const status = document.querySelector('#status');
const session = document.querySelector('#session');
const screen = document.querySelector('#canvas');
const guestDirectory = '/home/username/toolkit-app';
const maxBytes = 700 * 1024 * 1024;

function relativePath(file) {
  return file.webkitRelativePath.split('/').slice(1).join('/');
}

folder.addEventListener('change', () => {
  const executables = Array.from(folder.files, relativePath)
    .filter(name => /\.exe$/i.test(name))
    .sort((left, right) => left.split('/').length - right.split('/').length || left.localeCompare(right));
  entry.replaceChildren(...executables.map(name => new Option(name, name)));
  status.textContent = executables.length ? '' : 'The selected folder has no Windows executable.';
});

async function enableIsolation() {
  if (crossOriginIsolated) return true;
  if (!navigator.serviceWorker || navigator.serviceWorker.controller) {
    throw new Error('Use HTTPS or localhost in a browser that supports cross-origin isolation.');
  }
  status.textContent = 'Enabling browser isolation. Choose the game folder again after this page reloads.';
  navigator.serviceWorker.addEventListener('controllerchange', () => location.reload(), { once: true });
  await navigator.serviceWorker.register('../../isolation.js');
  return false;
}

form.addEventListener('submit', async event => {
  event.preventDefault();
  const files = Array.from(folder.files);
  const executable = entry.value;
  if (!files.some(file => relativePath(file) === executable)) return;
  if (files.reduce((sum, file) => sum + file.size, 0) > maxBytes) {
    status.textContent = 'This folder exceeds the 700 MiB import limit.';
    return;
  }

  form.querySelector('button').disabled = true;
  try {
    if (!await enableIsolation()) return;
    const ready = await fetch('runtime/wine64-launcher.js', { method: 'HEAD' });
    if (!ready.ok) throw new Error('Prepare the optional Boxedwine64 runtime using the README.');
    status.textContent = 'Preparing game files in this browser…';
    const archive = new JSZip();
    for (const file of files) {
      const path = relativePath(file);
      if (path.split('/').some(part => !part || part === '.' || part === '..' || /[:<>|?*\\"\x00-\x1f]/.test(part))) {
        throw new Error('The game folder contains an unsupported file name.');
      }
      archive.file(guestDirectory.slice(1) + '/' + path, file);
    }
    const bytes = await archive.generateAsync({ type: 'uint8array', compression: 'STORE' });
    const slash = executable.lastIndexOf('/');
    window.win32ToolkitBoot = {
      bytes,
      directory: guestDirectory + (slash >= 0 ? '/' + executable.slice(0, slash) : ''),
      program: 'Z:' + (guestDirectory + '/' + executable).replaceAll('/', '\\'),
      runtime: 'runtime/'
    };
    form.hidden = true;
    session.hidden = false;
    const launcher = document.createElement('script');
    launcher.src = 'runtime/wine64-launcher.js';
    launcher.onerror = () => {
      delete window.win32ToolkitBoot;
      form.hidden = false;
      session.hidden = true;
      launcher.remove();
      status.textContent = 'The Boxedwine64 runtime could not load.';
    };
    document.body.append(launcher);
  } catch (error) {
    status.textContent = error.message;
  } finally {
    form.querySelector('button').disabled = false;
  }
});

document.querySelector('#expand').onclick = () => screen.requestFullscreen().catch(error => {
  status.textContent = error.message;
});
document.querySelector('#restart').onclick = () => location.reload();
screen.addEventListener('pointerdown', () => screen.focus());
void enableIsolation().catch(error => { status.textContent = error.message; });
