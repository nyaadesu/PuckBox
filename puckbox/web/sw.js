// Keeps a copy of the page so it opens without a connection. A newer one is used whenever it can be fetched.
self.addEventListener("fetch", (event) => {
  if (event.request.method !== "GET") return;
  event.respondWith(caches.open("puckbox").then(async (cache) => {
    try {
      const fresh = await fetch(event.request, { cache: "no-cache" });
      if (fresh.ok) await cache.put(event.request, fresh.clone());
      return fresh;
    } catch (error) {
      return (await cache.match(event.request)) || Promise.reject(error);
    }
  }));
});
self.addEventListener("install", (event) => event.waitUntil(caches.open("puckbox")
  .then((cache) => cache.addAll(["./", "app.js", "manifest.webmanifest", "icon.svg"]))));
