# Better24 Project Roadmap

**Core Principle:** Strict separation of game content (decks/puzzles), game mechanics (exact rational solver, difficulty classifier, reducer, hints, bots), and visual presentation (modern mobile + retro tabletop themes + 4 original NanoBanana 3 card decks) — anchored by a cross-language verified mathematical contract.

**Crew (AI Employee Factory):**
- **Chief / Planner:** Gemini 4 Neon High
- **Supervisor:** Sol 6.2 High
- **Art Department:** Google NanoBanana 3 (`image-generator`)
- **Implementation:** Two parallel Gemini 4 Hydrogen High workers (`phase1/web-docker` & `phase2/apple-swiftui`)
- **Independent Reviewer:** Opus 5.5 High

## Phase 0 — Canonical Mathematical Engine & Cross-Language Parity Gate *(COMPLETED & ACCEPTED — `4f6875f`)*
- Zero-dependency pure TypeScript engine (`packages/engine`, `tsc --noEmit` strict `NodeNext` + `erasableSyntaxOnly`, `typescript 7.0.2` dev-only Apache-2.0) + pure Swift 6 package (`apple/Better24Engine`, `.iOS(.v17), .macOS(.v14)`, custom 128-bit arithmetic, 0 warnings).
- Exact rational arithmetic (`p/q`), exhaustive solver, signed structural normal form, AST-preserving formatter, 5-factor difficulty classification (`186` 1-dot / `195` 2-dot / `23` 3-dot / `91` unsolvable = `404/495` solvable, `1,297` canonical solutions), step-by-step tile-merging reducer, strict expression parser/verifier, 3-tier tournament hints, deterministic non-LLM bots, SplitMix64 deck generator (`classic_1_9`, `playing_cards_a10`, `playing_cards_ak`), and anonymous local solve-time telemetry schema.
- Cross-language golden differential parity gate (`tests/check_parity.py`) verified **`0` diffs** + Opus 5.5 High independent audit across all 3,801,600 legal binary trees (`VERDICT: ACCEPTED`).

## Phase 1 — Engine N1–N7 Polish, Web PWA & Hardened Docker Multiplayer Service *(COMPLETED & ACCEPTED — `78dd368`)*
- Closed all Opus Phase 0 edge items `N1–N7` (`196` parity vectors, `0` TS/Swift diffs, upgraded independent Python oracle).
- Smartphone-friendly Web PWA (`web/`, 0 runtime deps, 71 kB JS bundle, static-only hashed Service Worker) supporting Modern Mobile + Retro Tabletop themes, all 4 WCAG-verified NanoBanana 3 decks (`assets/decks/manifest.json`), Solo, Timed Blitz, Daily 10-Card Seed, vs. Bots, 4-Corner Tabletop Buzzer, and Real-Time **"With Friends"** rooms.
- Hardened Node 24 TypeScript WebSocket server (`server/`, `ws` MIT only) supporting both *Tournament Claim-and-Lock* and *Simultaneous Race*, monotonic server clocks, bounded seats/rooms/per-IP limits, empty-room & idle-room eviction, `TRUST_PROXY=0|1` CIDR checks, strict CSP/Origin/Host checks, and 25s ping/pong heartbeats.
- Security-hardened multi-stage Docker service (`docker/Dockerfile`, `docker/docker-compose.yml`: UID `10001`, `read_only: true`, `cap_drop: ALL`, `no-new-privileges`, `127.0.0.1:8024`, zero host mounts) verified live locally over direct loopback and `nginx:alpine` reverse proxy (`make test-docker`). *(Live deployment to `192.168.8.10` intentionally deferred to separate operator rollout.)*

## Phase 2 — Native Apple App (SwiftUI: iPhone, iPad Tabletop & Apple Silicon Mac) *(COMPLETED & ACCEPTED — `d430539`)*
- 100% offline, zero-network, App-Store-ready SwiftUI Multiplatform app (`apple/Better24App/`, Swift 6 strict concurrency, `0` warnings, `PrivacyInfo.xcprivacy`, zero third-party packages, `app-sandbox` only with zero network entitlements).
- Bundles all 4 NanoBanana 3 card decks + App Icon, atomic versioned local persistence (`schemaVersion: 1`, max 500 records, corrupt-file recovery), injectable monotonic clocks, and background/mode-switch timer pausing.
- Tailored portrait **iPhone** UI, dedicated **iPad** landscape/portrait split workspace + **signature 4-sided rotated tabletop multiplayer** (`0°/90°/180°/270°` stations & rotated active-solver pad), and native **Apple Silicon Mac** build (`⌘N`, `⌘Z`, `⌘R`, `⌘⇧H`, `⌘1..4`, hardware keyboard `1–4`, `+−×÷`, `Q/P/Z/M`).
- Verified via `apple/Better24App/verify_apple_app.sh` across `iPhone 17 Pro`, `iPad mini (A17 Pro)`, and native `macOS (arm64)` Debug & Release builds. *(Physical iPhone/iPad device playtesting and Apple Developer distribution signing remain pending.)*

## Phase 3 — Native Lunduke Computer Operating System (LCOS / Devuan Linux) Edition *(COMPLETED & ACCEPTED — `6a5db96`)*
- Pure C11 mathematical engine (`linux/src/b24_engine.{h,c}`, guarded internal `__int128`, ASan/UBSan + `0 leaks / 0 bytes` under macOS `leaks`) verified at **`0` byte-for-byte diffs across TypeScript, Swift 6, and C11** on all `208` parity vectors + `31` bot replays.
- Deterministic stdlib-Python + `djpeg` NanoBanana 3 PNG deck pipeline (`scripts/build_linux_decks.py`) + bounded pure-C RGBA8 PNG codec (`b24_png.{h,c}`, `10,000` CRC-aware ASan/UBSan fuzz inputs clean).
- Authentic 90's beveled-chrome SDL2 (`dlopen("libSDL2-2.0.so.0")`, ABI >= 2.0.14) frontend with built-in 8×16 VGA font, all 4 NanoBanana 3 decks, Solo/Blitz/vs. Bots/4-Player `Q/P/Z/M` Buzzer, atomic XDG INI + 500-record telemetry persistence, reproducible root-owned `x86_64` tarball (`GLIBC <= 2.29`), and live verification inside `LCOS 1.0.2`.
