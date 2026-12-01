const status = document.querySelector('#status');
try {
  if (!crossOriginIsolated) {
    if (!navigator.serviceWorker) throw new Error('Use HTTPS or localhost to enable browser isolation.');
    if (navigator.serviceWorker.controller) throw new Error('The browser applied a policy that prevents cross-origin isolation.');
    // Keep the scope at the project root so the engine and its workers get the same headers.
    const controlled = new Promise((resolve, reject) => {
      const timeout = setTimeout(() => reject(new Error('The browser could not activate the isolation service worker.')), 8000);
      navigator.serviceWorker.addEventListener('controllerchange', () => {
        clearTimeout(timeout);
        resolve();
      }, { once: true });
    });
    await Promise.all([navigator.serviceWorker.register('../isolation.js'), controlled]);
    location.reload();
  } else {
    const url = '../engines/webwindows/runtime/web/';
    const response = await fetch(url + 'worker.mjs', { method: 'HEAD' });
    if (!response.ok) throw new Error('Install the optional WebWindows files using the instructions in the README.');
    location.replace(url + '?wine=1');
  }
} catch (error) {
  status.textContent = error.message;
}
