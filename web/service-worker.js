const CACHE_NAME = 'boardroom-chess-v1';
const ROOT = new URL('./', self.location.href).pathname;
const ASSETS = [
  ROOT,
  ROOT + 'index.html',
  ROOT + 'styles.css',
  ROOT + 'app.js',
  ROOT + 'engine-worker.js',
  ROOT + 'chess-engine.js',
  ROOT + 'chess-engine.wasm'
];

self.addEventListener('install', event => {
  event.waitUntil(caches.open(CACHE_NAME).then(cache => cache.addAll(ASSETS)).then(() => self.skipWaiting()));
});

self.addEventListener('activate', event => {
  event.waitUntil(caches.keys().then(keys => Promise.all(keys.filter(key => key !== CACHE_NAME).map(key => caches.delete(key)))).then(() => self.clients.claim()));
});

self.addEventListener('fetch', event => {
  if (event.request.method !== 'GET' || new URL(event.request.url).origin !== self.location.origin) return;
  event.respondWith(caches.match(event.request).then(cached => {
    if (cached) return cached;
    return fetch(event.request).then(response => {
      if (response.ok) {
        const copy = response.clone();
        caches.open(CACHE_NAME).then(cache => cache.put(event.request, copy));
      }
      return response;
    }).catch(() => event.request.mode === 'navigate' ? caches.match(ROOT + 'index.html') : Promise.reject(new Error('Offline asset unavailable')));
  }));
});
