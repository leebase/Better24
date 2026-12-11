# Better24 — Phase 1 Report: Engine N1–N7 Hardening, Web PWA, Multiplayer Server & Hardened Docker Service

**Implementation:** Gemini 4 Hydrogen High (Workstream A)  
**Branch:** `phase1/web-docker`  
**Plan & Contract:** `docs/PHASE1-PLAN.md` (`P1-A1..P1-A8`) & `docs/ENGINE-CONTRACT.md`  
**Repository License:** Apache License, Version 2.0 (`LICENSE`)

---

## 1. Phase 0 Hardening (`N1–N7`, `P1-A2`)

All seven non-blocking Phase 0 findings were closed across `docs/ENGINE-CONTRACT.md`, `packages/engine/`, `apple/Better24Engine/`, and `tests/check_parity.py` while preserving the Swift package product name `Better24Engine`, all public method signatures, `Sendable` conformances, and `.iOS(.v17)` / `.macOS(.v14)` deployment floors:

- **N1 (`Rational` decode bounds):** `parseRationalStrings` (TS) and `Rational.parseStrings` (Swift) now enforce strict syntax (`-?(?:0|[1-9][0-9]*)`) -> `DIV_BY_ZERO` (`den == 0`) -> raw `|num| <= Int64.max && |den| <= Int64.max` -> `OVERFLOW` **before** GCD reduction (`2^129 / 2^67 -> OVERFLOW`, `2^129 / 0 -> DIV_BY_ZERO`, `(2*M) / 2 -> OVERFLOW`), while preserving wide 128-bit arithmetic and post-reduction bounds checks in `add/sub/mul/div`.
- **N2 (Strict seed parsing):** Every string seed entry point (`new SplitMix64(str)`, `parseU64Seed`, and `SplitMix64.parseSeed`) enforces the unsigned ASCII decimal grammar `^(?:0|[1-9][0-9]*)$` within `0 .. 2^64 - 1`, rejecting `"+5"`, `"-0"`, `"0x10"`, `" 42 "`, `"01"`, and `2^64`.
- **N3 (`nextBelow` upper bound):** Contract, TS, and Swift enforce `1 <= n <= 2^64 - 1` (`UInt64.max`), pinned through both CLIs for `0` (`INVALID_ARGUMENT`), `1`, `UInt64.max`, and `2^64` (`INVALID_ARGUMENT`).
- **N4 (Telemetry `solveMs` cap):** Contract, TS (`validateSolveRecord`), and **both** Swift overloads (`validateSolveRecord(_ raw: RawSolveRecord)` and `validateSolveRecord(_ record: SolveRecord)`) enforce `1 .. 9007199254740991` (`2^53 - 1`).
- **N5 (Independent Python oracle coverage):** `tests/check_parity.py` independently computes and asserts exact equality for per-key winning representatives, sorted distinct `solutions`, `preferredSolution`, hint tiers 1–3, exact bot roll outcomes/timings/execution steps across all 60 bot vectors, exact Fisher-Yates shuffled Classic & Playing-Card deals, and zero extra RNG draws in `guaranteedSolvable: true` mode (matching the filtered `guaranteedSolvable: false` stream).
- **N6 (`compareAscii`):** Removed Swift's Unicode-normalization `==` shortcut in favor of raw UTF-8 byte comparison (`Array(a.utf8) == Array(b.utf8)`), verified in both orders with `"\u{212A}"` vs `"K"`.
- **N7 (§2.1 negative additive bag-swap clarification):** Clarified in `docs/ENGINE-CONTRACT.md` §2.1 that negative additive subtrees swap the full `posTerms` and `negTerms` bags (including zero-valued boundary terms), pinned with `((3 - 3) * 4 + 2) - 8` vs `8 - ((3 - 3) * 4 + 2)`.

---

## 2. Web PWA & Shared Deck Contract (`web/`, `P1-A8`)

- **Shared Deck Contract:** `web/scripts/check-decks.mjs` and `web/vite.config.mjs` validate `assets/decks/manifest.json` (`schemaVersion: 1`), all 4 NanoBanana 3 themes (`linen-classic`, `midnight-deco`, `retro-90s`, `botanical-salon`), and `assets/icon/app-icon-1024.png` on every build/test, failing the build if any referenced asset is missing. `resolveDeckTheme` falls back safely to `defaultDeckId` (`linen-classic`) if a saved theme ID is unknown/removed. Automated tests in `web/tests/decks.test.mjs` verify that adding/removing presentation themes alters zero engine outputs or replay fixtures.
- **Visual & Accessibility Features (shaped by Modern Web Guidance):**
  - Classic `1–9` square 4-quadrant cards render `face.jpg` via `<img>` (compatible with strict `style-src 'self'` CSP), deterministic quadrant rotations (`0/90/180/270`), red accent ink + color-independent `sixNineUnderline` on `6` and `9`, and central geometric SVG diamond difficulty pips.
  - Playing Cards (`A–10`, `A–K`) render crisp vector SVG suits (`♠ ♥ ♦ ♣`), `sixNineUnderline` on `6` and `9`, and rank helpers (`=1`, `=11..13`).
  - Both **Modern Mobile** (default) and **Retro Tabletop** felt UI surfaces, plus live switching across all 4 deck themes.
  - All 5 play modes: **Solo Deck Run** (with 3-tier hints, authentic *"No Solution"* mode, and local `localStorage` telemetry), **Timed Blitz** (3-minute sprint + UTC Daily 10-Card Seed), **vs. Non-LLM Bots** (`easy/medium/hard/master`), **Same-Device 4-Corner Tabletop Buzzer** (`2–4` players, rotated top pads, `Q/P/Z/M`), and **Real-Time "With Friends"** WebSocket rooms.
  - Zero untrusted `innerHTML` (all DOM updates use `document.createTextNode` / `textContent`), native `<dialog>` modals with `overscroll-behavior: contain`, `>= 44px` touch targets, `manifest.webmanifest`, and Service Worker (`sw.js`) caching static assets only while explicitly excluding `/ws`, `/healthz`, and `/api/*`.

---

## 3. Hardened WebSocket Server (`server/`, `P1-A3..P1-A6`)

- **Protocol & Identity (`v: 1`):** Issues opaque `roomInstanceId`, `seatId`, monotonic `connectionGen`, `roundId`, `claimId`, and `reducerRevision`; bounded 64-entry per-seat `cmdId` dedup cache; `6`-char `roomCode` paired with unguessable `inviteSecret`; expiring high-entropy `resumeToken` sent privately in `welcome` (stored in `sessionStorage`, never in URLs/logs/broadcasts) with atomic socket takeover (`4001`).
- **Deterministic Room State Machine:** Serialized per-room transitions guarded by `process.hrtime.bigint()` (`now >= deadline` checked on every incoming command and timer). Supports **Tournament Claim-and-Lock** (disconnect grace `min(5000ms, remainingShotClock)` without extending shot clock, single forfeit lockout per round, all-forfeit reveal/advance, host departure promotion) and **Simultaneous Speed Race** (private per-seat reducers, first valid win in receive order).
- **Proof Verification & Privacy:** `server/src/proof.ts` precomputes Classic 495 analyses once at boot, replays 3 legal merges or verifies `<= 128`-byte expressions (requiring matching canonical key if both are supplied), keeps seeds/future hands/solutions server-side, and hides `difficultyDots` during active `guaranteedSolvable: false` rounds so solvability cannot be inferred prior to round end.
  - **Honest Security Note:** Server-authoritative proof verification prevents illegal merges, wrong-number submissions, clock extensions, and unauthorized moves; however, because 24 is a deterministic math puzzle, an automated client-side solver can still compute and submit a mathematically valid solution within protocol rules.
- **Resource Bounds & Proxy Trust:** Explicit `TRUST_PROXY=0|1` + `TRUSTED_PROXY_CIDR` with IPv4/IPv6 CIDR matching and `::ffff:` normalization; exact `Host` & `Origin` validation on `/ws` upgrade; `perMessageDeflate: false`; `maxPayload: 4096`; HTTP `headersTimeout=10s`, `requestTimeout=15s`, `maxHeaderSize=8192`; pre-join timeout (`10s`) and socket cap (`50`); total connection cap (`200`); max rooms (`50`); max seats (`8`); outbound `bufferedAmount` cap (`65536`); bounded LRU rate limiters (`10000` entries); idle-room wall-clock eviction (`15m` ignoring pings); and strict CSP/security headers (`default-src 'self'`, zero `'unsafe-inline'`).

---

## 4. Docker Hardening, LAN Host Checklist & Live Verification (`docker/`, `P1-A7`)

- **Container & Compose (`docker/Dockerfile`, `docker/docker-compose.yml`):** Multi-stage `node:24-alpine` running as `USER 10001:10001` with `read_only: true`, `cap_drop: [ALL]`, `no-new-privileges:true`, `pids_limit: 128`, `mem_limit: 256m`, `ports: ["127.0.0.1:8024:8024"]`, zero host mounts, and `/healthz` healthcheck.
- **Live Deployment Boundary:** Live deployment to a LAN Linux Docker host was **not executed** in Phase 1 (completed post-merge as a separate operator rollout).
- **LAN Linux Host Deployment Checklist (Phase 2/Ops):**
  1. **Architecture:** Build for target CPU (`linux/amd64` on x86_64 Linux via `docker buildx build --platform linux/amd64` if built on Apple Silicon).
  2. **Port Isolation:** Publish only on `127.0.0.1:8024:8024` (confirm port `8024` is free with `ss -tulpn | grep 8024`).
  3. **Reverse Proxy (`docker/nginx-better24.conf.example`):** Configure TLS termination with unconditional `proxy_set_header X-Real-IP $remote_addr;` and `proxy_set_header Host $http_host;`.
  4. **Container Env:** Set `TRUST_PROXY=1`, `TRUSTED_PROXY_CIDR=127.0.0.1/32,172.16.0.0/12`, exact `ALLOWED_HOSTS`, exact `ALLOWED_ORIGINS`, and `CSP_CONNECT_SRC='self' wss://<domain>`.

---

## 5. Remediation Round 1 (`B1–B3` & Polish Hardening)

Following Opus 5.5 High's Phase 1 review, all 3 blocking defects and 5 polish items were resolved and regression-tested:

- **B1 — Bounded Room Seat Table (`server/src/room.ts`):** `leave_room` cleanly removes departed seats from `room.seats` (and `forfeitedSeatIds`), `addSeat` enforces a hard `2 * maxSeatsPerRoom` seat-record cap with stale-seat pruning, and join/leave churn no longer resets `lastProgressNs` (preserving idle-room eviction). Verified with `110` join→leave cycles (`room.seats.size <= 2 * maxSeatsPerRoom`) plus active-churn idle eviction.
- **B2 — Host Handover on Disconnect/Resume/Join (`server/src/room.ts`):** Unified host grace tracking (`hostGraceDeadlineNs`) inside `syncDeadlines` and `scheduleNextDeadline`, and added `ensureHostHandoverOnConnect` in both `addSeat` and `resumeSeat` so a disconnected host is replaced after grace (or immediately if grace has already elapsed) even when nobody else was connected when the host dropped. Verified via exact regression (`A` hosts, `B` joins → `B` disconnects → `A` disconnects → `B` resumes, waits past grace, becomes host, and `start_game` succeeds) plus post-grace `join_room` takeover.
- **B3 — Per-IP Room Cap & Short Empty-Room Eviction (`server/src/room.ts`, `server/src/server.ts`):** Added `maxActiveRoomsPerIp` (default `3`, returning `TOO_MANY_ROOMS`) and `emptyRoomIdleMs` (default `60_000` when `connectedCount === 0`, checked on periodic sweep and at the start of `createRoom`). Verified via a 205-step (`2400s`) deterministic fake-clock test at maximum rate-limited cadence proving `rooms.size <= 3 < 50` and a second IP always succeeds, plus live WebSocket `TOO_MANY_ROOMS` and empty-room reclamation checks.
- **Polish Hardening:**
  - **WebSocket Heartbeat (`server/src/server.ts`, `web/src/ws-client.ts`, `web/src/main.ts`):** Added server-side protocol `ping`/`pong` keepalive (`25s`) terminating unresponsive half-open sockets and client-side `25s` JSON `ping` keepalive while keeping idle-room wall-clock eviction (`4008`) independent of pings.
  - **File Stream Error Handling (`server/src/server.ts`):** Attached `.on("error", ...)`, `.on("open", ...)`, and `res.on("close", ...)` to `fs.createReadStream` (plus `fs.access` on `HEAD`) so filesystem read errors return HTTP `500` cleanly without crashing Node.
  - **Nickname Sanitization (`server/src/room.ts`):** Stripped Unicode bidi controls (`\u202A-\u202E`, `\u2066-\u2069`, `\u200E-\u200F`), zero-width chars (`\u200B-\u200D`, `\uFEFF`), and C0/C1 controls.
  - **Service Worker Cache Versioning (`web/vite.config.mjs`):** Versioned `CACHE_NAME` by SHA-256 build hash (`better24-static-d87e7ce132d0`), excluded query-string requests (`url.search !== ""`), and restricted caching to clean static asset paths.
  - **4-Quadrant Contrast Sampling (`tests/capture_web_screenshots.mjs`):** Updated contrast sampling to evaluate all 4 actual numeral quadrant regions (`top`, `right`, `bottom`, `left`) plus the center difficulty pips region.

---

## 6. Verification Results & Screenshots

All automated gates passed with exit code `0`:
- `make test-all`: TS engine `10/10`, Swift 6 `7/7` (`0` warnings), Python parity oracle `196` vectors (`0` diffs across all 495 Classic hands, 1,297 canonical solutions, hint tiers 1–3, 207 Playing-Card hands, 60 bot decisions, and 31 reducer replays).
- `make build-web && make test-web`: Vite production bundle built cleanly (`dist/index.html` 0.85 kB, CSS 13.51 kB, JS 71.58 kB); `4/4` shared deck contract tests passed.
- `make test-server`: `12/12` server security, Claim-and-Lock, Simultaneous Race, reconnect, rate-limit, idle-eviction, B1–B3, heartbeat, stream-error, and bidi-sanitization tests passed.
- `make test-docker`: Built and started `docker/docker-compose.yml` (`better24-p1-test`), verified UID/GID `10001:10001`, read-only rootfs write failure, zero mounts, `cap_drop: ["ALL"]`, `no-new-privileges:true`, loopback `127.0.0.1:8024`, strict security headers, live 2-client WS Claim-and-Lock + Simultaneous Race + reconnect + spoofed `X-Real-IP` rate limit, **and** live `nginx:alpine` reverse-proxy WS verification.
- Headless Chrome (`412x915` mobile viewport, `tests/capture_web_screenshots.mjs`): Verified `0` runtime errors, `0` horizontal overflow, WCAG 2.2 AA contrast ratios across all 4 numeral quadrants + center pips on composited `face.jpg` pixels across all 4 decks (`>= 11.78:1` primary, `>= 5.18:1` red accent, `>= 4.55:1` pips), and captured:
  - `build/smoke-web/mobile_solo.png`
  - `build/smoke-web/mobile_retro_teal.png`
  - `build/smoke-web/tabletop_4corner.png`
  - `build/smoke-web/friends_room.png`

---

## 7. Dependency & License Audit

All npm dependencies are strictly permissive (`Apache-2.0`, `MIT`, `ISC`, `BSD-3-Clause` only) with **0** vulnerabilities in `npm audit` across every workspace:

| Package | Runtime Dependencies | Dev Dependencies | Lockfile License Counts | `npm audit` |
|---|---|---|---|---|
| `packages/engine` | **0** | `typescript` (`7.0.2`, `Apache-2.0`) | `Apache-2.0`: 21 | `0` total (`0` high/critical) |
| `web` | **0** (bundled from `@better24/engine`) | `vite` (`^6.3.5`, `MIT`), `typescript` (`^7.0.2`, `Apache-2.0`) | `MIT`: 62, `Apache-2.0`: 21, `ISC`: 1, `BSD-3-Clause`: 1 | `0` total (`0` high/critical) |
| `server` | `ws` (`8.23.2`, `MIT`, zero transitive deps) | `@types/node` (`^24.0.0`, `MIT`), `@types/ws` (`^8.18.1`, `MIT`), `typescript` (`^7.0.2`, `Apache-2.0`) | `MIT`: 4, `Apache-2.0`: 21 | `0` total (`0` high/critical) |
