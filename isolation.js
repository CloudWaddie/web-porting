// Supply the isolation headers WebAssembly workers need on a static host.
self.addEventListener('install', () => self.skipWaiting());
self.addEventListener('activate', event => event.waitUntil(self.clients.claim()));
self.addEventListener('fetch', event => {
  if (new URL(event.request.url).origin !== location.origin) return;
  event.respondWith((async () => {
    const response = await fetch(event.request);
    if (response.status === 0) return response;
    const headers = new Headers(response.headers);
    headers.set('Cross-Origin-Opener-Policy', 'same-origin');
    headers.set('Cross-Origin-Embedder-Policy', 'require-corp');
    const nullBody = response.status === 101 || response.status === 204 || response.status === 205 || response.status === 304;
    return new Response(nullBody ? null : response.body, { status: response.status, statusText: response.statusText, headers });
  })());
});
