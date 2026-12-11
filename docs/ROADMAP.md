# Better24 Project Roadmap

**Core Principle:** Strict separation of game content (decks/puzzles), game mechanics (exact rational solver, difficulty classifier, reducer, hints, bots), and visual presentation (modern mobile + retro tabletop themes) — starting with a cross-language verified mathematical engine before building frontends.

**Crew (AI Employee Factory):**
- **Chief / Planner:** Gemini 4 Neon High
- **Supervisor:** Sol 6.2 High
- **Implementation:** Gemini 4 Hydrogen High
- **Independent Reviewer:** Opus 5.5 High

## Phase 0 — Canonical Mathematical Engine & Cross-Language Parity Gate *(COMPLETED & ACCEPTED — `4f6875f`)*
- Zero-dependency pure TypeScript engine (`packages/engine`, `tsc --noEmit` strict `NodeNext` + `erasableSyntaxOnly`, `typescript 7.0.2` dev-only Apache-2.0) + pure Swift 6 package (`apple/Better24Engine`, `.iOS(.v17), .macOS(.v14)`, custom 128-bit arithmetic, 0 warnings).
- Exact rational arithmetic (`p/q`), exhaustive solver, signed structural normal form, AST-preserving formatter, 5-factor difficulty classification (`186` 1-dot / `195` 2-dot / `23` 3-dot / `91` unsolvable = `404/495` solvable, `1,297` canonical solutions), step-by-step tile-merging reducer, strict expression parser/verifier, 3-tier tournament hints, deterministic non-LLM bots, SplitMix64 deck generator (`classic_1_9`, `playing_cards_a10`, `playing_cards_ak`), and anonymous local solve-time telemetry schema.
- Cross-language golden differential parity gate (`tests/check_parity.py`) verified **`0` diffs** across all 177 vectors + independent Opus 5.5 High audit across all 3,801,600 legal binary trees (`VERDICT: ACCEPTED`; non-blocking input-edge items `N1–N7` queued for Phase 1 kickoff).

## Phase 1 — Hardened Web PWA + Real-Time "With Friends" Docker Service *(PLANNED)*
- Mobile-first PWA with thumb-friendly tile merging, **multiple selectable original card deck visual themes** (original artwork generated with NanoBanana 3 / `image-generator` + crisp overlaid typography/suits so numbers, red 6s/9s, and difficulty dots remain razor-sharp at every resolution), Modern Mobile default + Retro Tabletop theme.
- Solo Deck Run, Timed Blitz, vs. Computer Bots, Same-Device 4-Corner Tabletop, and Real-Time WebSocket Rooms (Tournament Claim-and-Lock + Simultaneous Race configurable per room).
- Security-by-construction Docker deployment (`node:24-alpine`, non-root UID, read-only rootfs, `cap_drop: ALL`, zero host mounts, rate limits, room expiry, zero PII) verified locally in Docker before deployment to `192.168.8.10`.

## Phase 2 — Native Apple App (SwiftUI: iPhone, iPad Tabletop & Apple Silicon Mac) *(PLANNED)*
- 100% offline / zero-infrastructure SwiftUI multiplatform app (App Store ready) sharing the same selectable NanoBanana 3 original card deck visual sets.
- Portrait iPhone UI, dedicated iPad landscape/portrait layout with 4-sided rotated tabletop multiplayer, expanded stats & history, and native Apple Silicon Mac build with full keyboard & mouse support.
- Verified on `iPhone 17 Pro` & `iPad mini (A17 Pro)` simulators + native Apple Silicon Mac execution.
