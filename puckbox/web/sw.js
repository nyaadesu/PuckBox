// Keeps a copy of the page so it opens without a connection. A newer one is used whenever it can be fetched.
// The host lets browsers reuse files for ten minutes, so ask it every time whether they have changed.
const fetchFresh = (request) => fetch(request, { cache: "no-cache" });

self.addEventListener("fetch", (event) => {
  // Only the page itself is kept: whether there is a newer update must never come from a copy.
  if (event.request.method !== "GET" || new URL(event.request.url).origin !== location.origin) return;
  event.respondWith(caches.open("puckbox").then(async (cache) => {
    try {
      const fresh = await fetchFresh(event.request);
      if (!fresh.ok) return fresh;
      await cache.put(event.request, fresh.clone());
      // Or the browser would reuse the script for those ten minutes without asking here.
      const headers = new Headers(fresh.headers);
      headers.set("cache-control", "no-cache");
      return new Response(fresh.body, { status: fresh.status, headers });
    } catch (error) {
      return (await cache.match(event.request)) || Promise.reject(error);
    }
  }));
});
// A new version of this file takes over at once, not after the page has been closed.
self.addEventListener("install", (event) => event.waitUntil(caches.open("puckbox").then(async (cache) => {
  for (const url of ["./", "app.js", "style.css", "manifest.webmanifest", "icon.svg"]) await cache.put(url, await fetchFresh(url));
  await self.skipWaiting();
})));
self.addEventListener("activate", (event) => event.waitUntil(self.clients.claim()));
