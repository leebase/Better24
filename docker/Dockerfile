# syntax=docker/dockerfile:1

FROM node:24-alpine AS builder
WORKDIR /src

# 1. Engine sources
COPY packages/engine/package.json packages/engine/package-lock.json ./packages/engine/
COPY packages/engine/tsconfig.json ./packages/engine/
COPY packages/engine/src ./packages/engine/src

# 2. Shared presentation assets
COPY assets ./assets

# 3. Web PWA build
COPY web/package.json web/package-lock.json ./web/
RUN cd /src/web && npm ci
COPY web/tsconfig.json web/vite.config.mjs web/index.html ./web/
COPY web/public ./web/public
COPY web/scripts ./web/scripts
COPY web/src ./web/src
RUN cd /src/web && npm run build

# 4. Multiplayer server build + production-only dependencies (ws only)
COPY server/package.json server/package-lock.json ./server/
RUN cd /src/server && npm ci
COPY server/tsconfig.json server/tsconfig.build.json ./server/
COPY server/src ./server/src
RUN cd /src/server && npm run build && rm -rf node_modules && npm ci --omit=dev

# 5. Minimal unprivileged runtime stage
FROM node:24-alpine AS runtime
RUN addgroup -g 10001 -S better24 && adduser -u 10001 -G better24 -S -D -H better24

WORKDIR /app/server
COPY --from=builder --chown=10001:10001 /src/server/package.json ./package.json
COPY --from=builder --chown=10001:10001 /src/server/node_modules ./node_modules
COPY --from=builder --chown=10001:10001 /src/server/dist ./dist
COPY --from=builder --chown=10001:10001 /src/web/dist /app/web/dist

ENV NODE_ENV=production \
    HOST=0.0.0.0 \
    PORT=8024 \
    WEB_DIST_DIR=/app/web/dist \
    TRUST_PROXY=0 \
    TRUSTED_PROXY_CIDR=127.0.0.1/32,::1/128

USER 10001:10001
EXPOSE 8024

HEALTHCHECK --interval=10s --timeout=3s --start-period=5s --retries=3 \
  CMD node -e 'fetch("http://127.0.0.1:8024/healthz").then((r) => process.exit(r.ok ? 0 : 1)).catch(() => process.exit(1))'

CMD ["node", "dist/server/src/index.js"]
