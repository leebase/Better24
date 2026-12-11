# Better24 — Phase 1 Implementation Plan: Web PWA + Hardened Docker Multiplayer Service

**Author / Planner:** Chief of Staff (Gemini 4 Neon High)  
**Supervisor:** Sol 6.2 High (`APPROVED_WITH_AMENDMENTS`, session `01a263a8-e6e6-7502-9646-7a1509fabf0e` — all 8 Phase 1 amendments `P1-A1..P1-A8` incorporated)  
**Implementation:** Gemini 4 Hydrogen High (Workstream A)  
**Independent Reviewer:** Opus 5.5 High  
**Repository:** Better24 (`main`)  
**License:** Apache License, Version 2.0 (`LICENSE`)

---

## 1. Common Base & Strict File Ownership (`P1-A1`)

- Branched from `main` AFTER committing `docs/PHASE1-PLAN.md`, `docs/PHASE2-PLAN.md`, and the finalized NanoBanana 3 `assets/decks/manifest.json` + 4 deck themes + app icon.
- **Owned paths for Phase 1 (`phase1/web-docker`):**
  - `docs/ENGINE-CONTRACT.md`, `packages/engine/`, `apple/Better24Engine/` (for `N1–N7` ONLY — preserving Swift package product name, all public API signatures, `Sendable` conformances, and `.iOS(.v17)` / `.macOS(.v14)` deployment floors so Phase 2 compiles & links seamlessly on merge!).
  - `tests/check_parity.py`, `tests/test_docker_security.py`, `Makefile`, `web/`, `server/`, `docker/`, `docs/PHASE1-REPORT.md`.
- **Forbidden paths for Phase 1:** NEVER edit `assets/decks/` or `apple/Better24App/`.

---

## 2. Phase 0 Edge Hardening (`N1–N7`, `P1-A2`)

Close all 7 non-blocking items from Opus Phase 0 review across TS + Swift + `docs/ENGINE-CONTRACT.md` + `tests/check_parity.py`:
- **N1 (`Rational` string decode):** Apply raw `|x| <= Int64.max` magnitude check at rational string decode (`parseRationalStrings` / `Rational.parseStrings`) BEFORE reducing; preserve exact syntax -> `DIV_BY_ZERO` -> `OVERFLOW` precedence (including oversized reducible operands like `2^129 / 2^67 -> OVERFLOW`, `2^129 / 0 -> DIV_BY_ZERO`), while preserving wide 128-bit arithmetic and post-reduction checks in `add/sub/mul/div`.
- **N2 (Strict seed parsing):** Enforce unsigned ASCII decimal grammar `^(?:0|[1-9][0-9]*)$` on every string seed entry point (including TS `new SplitMix64(str)` and Swift `SplitMix64.parseSeed`), rejecting `"+5"`, `"-0"`, `"0x10"`, `" 42 "`.
- **N3 (`nextBelow` bound):** Specify and enforce `1 <= n <= 2^64 - 1` (`UInt64.max`) in `docs/ENGINE-CONTRACT.md`, TS, and Swift; pin parity tests for `0` (error), `1`, `UInt64.max`, and `2^64` (error) through both CLIs.
- **N4 (Telemetry `solveMs` max):** Explicitly cap valid `solveMs` at `1 .. 9007199254740991` (`2^53 - 1`, `Number.MAX_SAFE_INTEGER`) in `docs/ENGINE-CONTRACT.md`, TS, and BOTH Swift telemetry validation overloads.
- **N5 (Independent Python oracle coverage):** Extend `tests/check_parity.py` to independently compute & verify per-key winning representatives, sorted distinct solutions, `preferredSolution`, hint tiers 1–2, exact bot roll outcomes & timings, exact shuffled Classic & Playing-Card deals, and zero extra RNG draws in guaranteed-solvable mode.
- **N6–N7:** Update Swift `compareAscii` to avoid Unicode-normalization `==` shortcut (`Array(a.utf8) == Array(b.utf8)`); test byte-distinct canonically equivalent strings (`"\u{212A}"` vs `"K"`) in both orders; clarify in `docs/ENGINE-CONTRACT.md` §2.1 that a negative additive sum swaps the full bags including zero-valued terms, with a pinned regression vector preserving all existing canonical keys.

---

## 3. Shared Deck Presentation Contract (`P1-A8`)

- Consume `assets/decks/manifest.json` (`schemaVersion: 1`, 4 decks: `linen-classic`, `midnight-deco`, `retro-90s`, `botanical-salon`) and source images directly (`assets/decks/<id>/{face,back}.jpg`) — keep ranks, deals, pips earned, scoring, and seeds strictly in game/engine code.
- Reject missing deck assets at build time (`scripts/check_decks.py` or build check) and fall back safely to `defaultDeckId` (`linen-classic`) if a user's saved theme ID is removed.
- Render a **color-independent orientation cue** (`sixNineUnderline`: crisp bottom underline beneath every `6` and `9`) in addition to high-contrast red accent ink (`>= 4.5:1` WCAG 2.2 AA verified against actual composited `face.jpg` pixels; pips `>= 3.0:1`).
- Automated test proving adding/removing a deck theme changes zero engine, scoring, or replay fixtures.

---

## 4. Web PWA Frontend (`web/`)

- Clean TypeScript + Vite PWA (every npm dependency license-audited in `docs/PHASE1-REPORT.md`, permissive Apache-2.0/MIT/ISC/BSD only, `0` high/critical vulnerabilities).
- **Visual Themes:** Modern Mobile (default) + Retro Tabletop felt toggle, plus live switcher across all 4 NanoBanana 3 decks (`Classic Linen`, `Midnight Art Deco`, `Retro 90's Desktop`, `Botanical Salon`).
- **Card Modes:** Classic `1–9` square 4-quadrant cards (rotated quadrant numerals, red + underlined 6s/9s, original geometric diamond difficulty pips) AND Playing Cards (`A–10` and `A–K`, crisp SVG suits, guaranteed-solvable or authentic 52-card deal with *"No Solution"* claim).
- **Tile-Merging UX:** Tap tile → operator (`+ − × ÷`) → tile → exact reduced fraction tile (`8/3`, `1/3`, `24`), single-step Undo/Reset, desktop keyboard shortcuts (`1–4`, `+ - * /`, `Backspace`, `R`, `H`, `Enter`), optional direct expression entry.
- **All 5 Play Modes:** Solo Deck Run (with 3-tier progressive hints + anonymous local solve-time telemetry in `localStorage`), Timed Blitz (3-min sprint + deterministic Daily 10-Card Seed), vs. Non-LLM Computer Bots (`easy/medium/hard/master`), Same-Device 4-Corner Tabletop Buzzer (4 corner pads + `Q/P/Z/M` keys), and Real-Time **"With Friends"** Multiplayer Rooms.
- **PWA & Offline:** Valid `manifest.webmanifest`, app icon from `assets/icon/app-icon-1024.png`, and Service Worker caching static assets ONLY for offline solo play — **strictly excluding `/ws`, `/healthz`, and any dynamic API endpoints** from the SW cache!
- Escape all user-supplied nicknames via safe DOM `textContent` / React-free strict escaping (zero `innerHTML` with untrusted strings).

---

## 5. Server-Authoritative Multiplayer & Security-by-Construction (`server/`, `P1-A3..P1-A6`)

Node 24 TypeScript (`node:http` + `ws` MIT-licensed WebSocket server; zero Express/ORM bloat):

### 5.1 Protocol, Identity & Replay Rules (`P1-A3`)
- Versioned JSON protocol (`v: 1`) with explicit `cmd`, `error`, and `snapshot` schemas.
- Server issues opaque **`roomInstanceId`**, **`seatId`**, monotonic **`connectionGen`**, **`roundId`**, **`claimId`** (for Claim-and-Lock), and tracks authoritative **`reducerRevision`** (which resets to `0` per deal; `roundId` prevents stale cross-round replays).
- Bounded per-seat command-ID deduplication cache (`cmdId`, last 64 commands) for idempotent mobile retries.
- Room lookup via short room code (`6` chars) **paired with an unguessable `inviteSecret` token** (carried in URL fragment `#join=CODE:SECRET` or separate join payload — never logged!).
- High-entropy, expiring **`resumeToken`** issued in the private `welcome` message (stored in client `sessionStorage`, NEVER in URLs, server logs, or room broadcasts); reconnect atomically invalidates the prior socket (`connectionGen += 1`).

### 5.2 Deterministic Per-Room Round State Machine (`P1-A4`)
- All room mutations (claim, step/submit, expiry, forfeit, disconnect, advance) serialized strictly per room using **`process.hrtime.bigint()`** monotonic server time (`expire` checked on both timer AND every incoming message: `now >= deadline` expires immediately even if a timer callback is delayed!).
- **Tournament Claim-and-Lock (default):**
  - First eligible seat to claim gets `claimId` + `shotClockMs` (default `15000ms`).
  - On disconnect while holding a claim: hold claim for `min(reconnectGraceMs=5000ms, remainingShotClock)`; resuming restores exact seat & reducer state **without extending the shot clock**.
  - Timeout, explicit leave, or invalid final submission forfeits that seat **once** and locks it out for the remainder of `roundId`.
  - When all seats forfeit or nobody claims before round timeout (`roundIdleMs`), reveal solution and cleanly advance to next round (or finish if deck exhausted / Blitz expired / target score reached). Host departure promotes next active seat cleanly.
- **Simultaneous Speed Race (room toggle):**
  - Each seat maintains its own private server-side reducer state (`seatId` + `roundId`).
  - First valid submission in server receive order wins `roundId` once and advances everyone cleanly.
- Malformed, stale (`wrong roundId / claimId / revision / connectionGen`), or unauthorized commands return structured errors and leave game state completely untouched.

### 5.3 Proof Verification & Information Privacy (`P1-A5`)
- Replay **exactly 3 legal merges** (`applyStep` × 3) from the server's ordered hand using live tile IDs, OR verify a strict `<= 128`-byte expression via `verifyExpression` (if both are supplied, both must evaluate to `24/1` with matching canonical key).
- Keep room PRNG seeds, future hands, and full `HandAnalysis` solutions strictly server-side (broadcast only current hand values, difficulty pips, deck metadata, public scores, active claim state, and revealed solution AFTER round end).
- Precompute/cache Classic `1–9` analyses once at server boot; keep exhaustive solving off the message hot path. Multiplayer deals **guaranteed-solvable** hands by default (with optional authentic 52-card mode supporting server-verified `"claim_no_solution"` scoring `+2` pts if unsolvable, forfeit if solvable). Document honestly in `docs/PHASE1-REPORT.md` that automated client solvers can still produce mathematically valid submissions.

### 5.4 Resource Bounds & Proxy Trust Boundary (`P1-A6`)
- **`TRUST_PROXY` explicit mode:**
  - `TRUST_PROXY=0` (default direct mode): derive client IP strictly from `socket.remoteAddress`, ignoring `X-Forwarded-For` / `X-Real-IP`.
  - `TRUST_PROXY=1` (reverse-proxy mode behind Beelink `.10` Nginx): accept `X-Real-IP` ONLY when `socket.remoteAddress` matches `TRUSTED_PROXY_CIDR` (e.g. `127.0.0.1` / Docker bridge subnet) where Nginx unconditionally overwrites `X-Real-IP $remote_addr`. Normalize IPv4-mapped IPv6 (`::ffff:127.0.0.1` -> `127.0.0.1`).
- **Exact Host & Origin validation** on WebSocket upgrade against configured `ALLOWED_ORIGINS` / `ALLOWED_HOSTS`.
- **Hard numeric limits:**
  - HTTP `headersTimeout = 10s`, `requestTimeout = 15s`, `maxHeaderSize = 8192`.
  - `ws`: `perMessageDeflate: false` (compression disabled against CRIME/zip-bomb DoS), `maxPayload: 4096` bytes, max total concurrent connections (`200`), max pre-join unauthenticated sockets (`50`, kicked after `10s` if not joined), max concurrent rooms (`50`), max seats per room (`8`), max outbound `bufferedAmount` (`65536` bytes — terminate slow consumers), per-IP room-create & message-burst token buckets with bounded LRU limiter table (`10000` entries), and **idle-room wall-clock eviction (`15m` without game progress, even if sockets keep answering pings!)**.
- **Strict HTTP security headers:** `Content-Security-Policy` (explicit `default-src 'self'; img-src 'self' data:; style-src 'self'; script-src 'self'; connect-src 'self' ws: wss:` — parameterized for deployment origin), `X-Content-Type-Options: nosniff`, `X-Frame-Options: DENY`, `Referrer-Policy: no-referrer`, `Permissions-Policy: camera=(), microphone=(), geolocation=()`.

---

## 6. Hardened Docker Delivery & Live Verification (`docker/`, `P1-A7`)

- `docker/Dockerfile`: Multi-stage `node:24-alpine`, compiles TS & Vite bundle in builder stage, runtime stage contains ONLY `dist/` + `web/dist/` + `assets/decks/` + production `node_modules` (`ws` only), runs as `USER 10001:10001`.
- `docker/docker-compose.yml`: `read_only: true`, `cap_drop: [ALL]`, `security_opt: [no-new-privileges:true]`, `pids_limit: 128`, `mem_limit: 256m`, `ports: ["127.0.0.1:8024:8024"]`, **zero host volume mounts**, healthcheck on `/healthz`.
- `docker/nginx-better24.conf.example`: Hardened reverse-proxy config for `.10` Beelink HTTPS/WSS (`proxy_set_header X-Real-IP $remote_addr`, WebSocket upgrade, `connect-src` notes).
- `tests/test_docker_security.py`:
  1. Builds and launches the exact `docker-compose.yml` service locally.
  2. Verifies effective UID `10001`, read-only rootfs write refusal, dropped caps, `no-new-privileges`, `pids_limit`, `mem_limit`, loopback `127.0.0.1:8024` binding, and zero host mounts.
  3. Tests direct loopback AND local Nginx proxy (if nginx container tested or local proxy check) for spoofed `X-Real-IP` rejection, exact `Origin` rejection, CSP/security headers, 2-client WebSocket Claim-and-Lock + Simultaneous Race gameplay, reconnect mid-claim, rate-limit enforcement, and clean teardown.
  4. Captures real rendered screenshots of the live Web PWA (`build/smoke-web/`: mobile portrait solo, retro tabletop theme, 4-corner tabletop mode, With Friends room) for Chief visual inspection!

---

## 7. Definition of Done (Phase 1)

- `make test-all` (`N1–N7` closed, `0` TS/Swift diffs, upgraded `N5` independent Python oracle green, `0` Swift warnings).
- `make build-web && make test-server` passes (`tsc --noEmit`, Vite build, all multiplayer/security/rate-limit/reconnect/proxy-trust tests pass).
- `make test-docker` passes against the live hardened Docker container on this Mac.
- Chief visual inspection of rendered Web PWA screenshots + Opus 5.5 High read-only independent review (`VERDICT: ACCEPTED`).
- Live deployment to `192.168.8.10` is **not executed** in Phase 1 (documented cleanly with arch & port-isolation checklist in `docs/PHASE1-REPORT.md`).
