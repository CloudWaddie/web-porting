const canvas = document.getElementById('canvas');
const status = document.getElementById('status');

var Module = {
  canvas,
  arguments: ['-r', Math.max(640, innerWidth) + 'x' + Math.max(480, innerHeight)],
  setStatus(message) {
    status.textContent = message || '';
  },
  onRuntimeInitialized() {
    status.textContent = '';
  },
  onAbort(reason) {
    status.textContent = 'OpenTTD stopped. ' + (reason || '');
  }
};
canvas.addEventListener('contextmenu', event => event.preventDefault());
