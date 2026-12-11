import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { defineConfig } from "vite";
import { validateDeckAssets } from "./scripts/check-decks.mjs";

const __dirname = path.dirname(fileURLToPath(import.meta.url));

function better24AssetsPlugin() {
  const repoRoot = path.resolve(__dirname, "..");
  const assetsRoot = path.join(repoRoot, "assets");

  return {
    name: "better24-assets",
    buildStart() {
      validateDeckAssets(assetsRoot);
    },
    configureServer(server) {
      validateDeckAssets(assetsRoot);
      server.middlewares.use((req, res, next) => {
        const urlPath = (req.url ?? "/").split("?")[0] ?? "/";
        if (urlPath === "/sw.js") {
          res.setHeader("Content-Type", "application/javascript; charset=utf-8");
          res.end("// Service worker active in production build.\n");
          return;
        }
        if (urlPath.startsWith("/assets/decks/") || urlPath === "/assets/icon/app-icon-1024.png") {
          const rel = urlPath.slice("/assets/".length);
          const resolved = path.resolve(assetsRoot, rel);
          if (!resolved.startsWith(assetsRoot + path.sep) || !fs.existsSync(resolved)) {
            res.statusCode = 404;
            res.end("Not found");
            return;
          }
          const ext = path.extname(resolved).toLowerCase();
          const mime =
            ext === ".json"
              ? "application/json; charset=utf-8"
              : ext === ".png"
                ? "image/png"
                : "image/jpeg";
          res.setHeader("Content-Type", mime);
          fs.createReadStream(resolved).pipe(res);
          return;
        }
        next();
      });
    },
    closeBundle() {
      const manifest = validateDeckAssets(assetsRoot);
      const distDir = path.resolve(__dirname, "dist");
      const distDecksDir = path.join(distDir, "assets", "decks");
      const distIconDir = path.join(distDir, "assets", "icon");
      fs.mkdirSync(distDecksDir, { recursive: true });
      fs.mkdirSync(distIconDir, { recursive: true });

      fs.copyFileSync(
        path.join(assetsRoot, "decks", "manifest.json"),
        path.join(distDecksDir, "manifest.json"),
      );
      fs.copyFileSync(
        path.join(assetsRoot, "icon", "app-icon-1024.png"),
        path.join(distIconDir, "app-icon-1024.png"),
      );

      const deckUrls = ["/assets/decks/manifest.json", "/assets/icon/app-icon-1024.png"];
      for (const deck of manifest.decks) {
        for (const relImg of [deck.faceImage, deck.backImage]) {
          const src = path.join(assetsRoot, "decks", relImg);
          const dst = path.join(distDecksDir, relImg);
          fs.mkdirSync(path.dirname(dst), { recursive: true });
          fs.copyFileSync(src, dst);
          deckUrls.push(`/assets/decks/${relImg}`);
        }
      }

      const bundleAssetsDir = path.join(distDir, "assets");
      const bundleUrls = [];
      for (const entry of fs.readdirSync(bundleAssetsDir, { withFileTypes: true })) {
        if (entry.isFile()) {
          bundleUrls.push(`/assets/${entry.name}`);
        }
      }

      const precacheUrls = Array.from(
        new Set(["/", "/index.html", "/manifest.webmanifest", ...bundleUrls, ...deckUrls]),
      );

      const hasher = crypto.createHash("sha256");
      for (const urlPath of [...precacheUrls].sort()) {
        hasher.update(urlPath);
        const diskPath =
          urlPath === "/"
            ? path.join(distDir, "index.html")
            : path.join(distDir, urlPath.replace(/^\/+/, ""));
        if (fs.existsSync(diskPath) && fs.statSync(diskPath).isFile()) {
          hasher.update(fs.readFileSync(diskPath));
        }
      }
      const buildHash = hasher.digest("hex").slice(0, 12);

      const swSource = `// Better24 PWA Service Worker (static assets only)
const CACHE_NAME = "better24-static-${buildHash}";
const PRECACHE_URLS = ${JSON.stringify(precacheUrls, null, 2)};
const PRECACHE_SET = new Set(PRECACHE_URLS);
const STATIC_ASSET_RE = /\\.(?:html|js|css|json|webmanifest|png|jpe?g|svg|ico)$/i;

self.addEventListener("install", (event) => {
  event.waitUntil(
    caches.open(CACHE_NAME).then((cache) => cache.addAll(PRECACHE_URLS)).then(() => self.skipWaiting()),
  );
});

self.addEventListener("activate", (event) => {
  event.waitUntil(
    caches.keys().then((keys) =>
      Promise.all(keys.filter((k) => k !== CACHE_NAME).map((k) => caches.delete(k))),
    ).then(() => self.clients.claim()),
  );
});

self.addEventListener("fetch", (event) => {
  const req = event.request;
  if (req.method !== "GET") return;
  const url = new URL(req.url);
  if (url.origin !== self.location.origin) return;
  // Strictly exclude WebSocket, healthcheck, dynamic endpoints, and query-string requests from SW cache.
  if (
    url.search !== "" ||
    url.pathname === "/ws" ||
    url.pathname.startsWith("/ws/") ||
    url.pathname === "/healthz" ||
    url.pathname.startsWith("/api/")
  ) {
    return;
  }
  const isCleanStaticPath =
    PRECACHE_SET.has(url.pathname) ||
    (url.pathname.startsWith("/assets/") && STATIC_ASSET_RE.test(url.pathname));
  if (!isCleanStaticPath) {
    return;
  }
  event.respondWith(
    caches.match(url.pathname).then((cached) => {
      if (cached) return cached;
      return fetch(req).then((resp) => {
        if (resp.ok && resp.type === "basic") {
          const clone = resp.clone();
          caches.open(CACHE_NAME).then((cache) => cache.put(url.pathname, clone)).catch(() => {});
        }
        return resp;
      });
    }),
  );
});
`;
      fs.writeFileSync(path.join(distDir, "sw.js"), swSource, "utf8");
    },
  };
}

export default defineConfig({
  plugins: [better24AssetsPlugin()],
  server: {
    port: 5173,
    fs: {
      allow: [path.resolve(__dirname, "..")],
    },
  },
  build: {
    outDir: "dist",
    emptyOutDir: true,
  },
});
