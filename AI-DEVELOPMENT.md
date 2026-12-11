# AI Development Methodology — How Better24 Was Built

Better24 is a public demonstration of **original multi-platform software development** using the **AI Employee Factory** — a structured engineering methodology where human product direction is paired with specialized AI models separated by role (planning, architecture supervision, parallel implementation, art direction, and independent adversarial quality assurance).

Unlike BetterSolitaire (which demonstrated intelligent reuse of mature open-source Scheme game scripts), **Better24 was engineered from scratch** — original mathematical engines in three languages, original card artwork, a hardened multiplayer service, and three distinct user interfaces — all governed by written contracts and evidence-based acceptance gates.

---

## 1. Core Principles

1. **Human Direction:** Lee Harrington established the product vision, chose the tile-merging interaction model, specified the three delivery targets (Web/Docker multiplayer, 100% offline Apple iOS/iPadOS/Mac, and native 90's-era Lunduke Computer Operating System Linux), commissioned the card decks, and caught real gameplay friction during live playtesting.
2. **Division of Intellectual Labor:** No model reviews its own code. Planning, supervision, implementation, artwork generation, and independent QA are strictly separated:

| Responsibility | Role / Model | What They Owned |
|---|---|---|
| **Product Owner** | **Lee Harrington** (Human) | Product vision, target platforms, licensing, art direction, and live playtesting acceptance |
| **Chief of Staff / Planner & Coordinator** | **Gemini 4 Neon High** | Engine contract, phased plans, worktree orchestration, art commissioning, WCAG audits, integration, and live deployment verification |
| **Architecture Supervisor** | **Sol 6.2 High** | Adversarial review of every phase plan before implementation began; issued binding amendments (`A1–A10`, Phase 1/2 amendments, `P3-A1..P3-A9`) |
| **Art Department** | **NanoBanana 3** | Original 4-deck card artwork (`face` + `back` for Classic Linen, Midnight Art Deco, Retro 90's Desktop, Botanical Salon) and `1024×1024` App Icon |
| **Implementation Engineering** | **Gemini 4 Hydrogen High** (dual parallel workers in Phases 1 & 2) | Built the TypeScript engine, Swift 6 engine, Web PWA, hardened Node 24/Docker multiplayer server, native SwiftUI app, and pure C11 + SDL2 LCOS Linux edition |
| **Independent QA & Acceptance** | **Opus 5.5 High** | Independent code audit, custom adversarial verification harnesses, pass/reject verdicts, and remediation verification across every phase |

3. **Evidence-Based Acceptance:** Nothing merges because an implementation worker claims it works. Every phase had a written Definition of Done, ran in an isolated Git worktree, and required an explicit **`VERDICT: ACCEPTED`** from Opus 5.5 High before merging to `main`.

---

## 2. Architecture Chosen by the Problem, Not Dogma

Two key architectural decisions shaped Better24 before a single UI line was written:

- **No forced Scheme reuse:** Coming directly off BetterSolitaire, we explicitly evaluated reusing Scheme for Better24 and rejected it. BetterSolitaire needed Scheme to preserve 91 inherited upstream games; Better24 had no inherited Scheme asset and needed exact-rational math across browsers, Apple devices, and native Linux.
- **Shared behavioral contract over lowest-common-denominator UI:** Rather than wrapping a single web view across every platform, we froze [`docs/ENGINE-CONTRACT.md`](docs/ENGINE-CONTRACT.md) first (Phase 0), proved **0 behavioral diffs** across TypeScript and Swift 6 on all `495` classic hands (`3,801,600` expression trees), and then launched **Phase 1 (Web + Docker)** and **Phase 2 (100% Offline Apple SwiftUI)** in parallel in isolated Git worktrees while NanoBanana 3 generated the artwork in parallel. When Lee later commissioned **Phase 3 (Native LCOS Linux)**, the exact same contract drove a pure C11 implementation checked by the permanent 3-way parity oracle.

---

## 3. Phased Execution & Transparent Commit History

The full development history is preserved on `main` so anyone can inspect the plans, supervisor amendments, implementations, independent review findings, and remediation commits:

| Phase | Scope | Supervisor Amendments | Independent QA Result | Key Commits |
|---|---|---|---|---|
| **Phase 0** | Canonical contract + TypeScript & Swift 6 exact-rational engines (`495` hands, `1,297` solutions, `0` diffs) | Sol 6.2 High: `A1–A10` folded (`4d001e2`) | **ACCEPTED** (Pass 1 — Opus wrote its own independent exhaustive harness) | `2e4bab8` → `4d001e2` → `4f6875f` |
| **Art Dept** | 4 NanoBanana 3 decks + `1024×1024` App Icon + `assets/decks/manifest.json` + pixel-level WCAG 2.2 AA audit | — | Verified pixel contrast (`>= 4.5:1` numerals & red 6/9, `>= 3.0:1` diamond pips) | `deea9df` |
| **Phase 1** | Engine `N1–N7` polish, Smartphone Web PWA, hardened Node 24/`ws` multiplayer server & Docker service | Sol 6.2 High amendments folded (`deea9df`) | Rejected Pass 1 (`B1–B3`) → Remediated (`78dd368`) → **ACCEPTED** (R1) | `3cb3b3e` → `78dd368` |
| **Phase 2** | 100% offline Native SwiftUI app (`iPhone`, `iPad` 4-sided rotated tabletop, Apple Silicon `Mac`) | Sol 6.2 High amendments folded (`deea9df`) | Rejected Pass 1 (`B1–B4`) → Remediated (`d430539`) → **ACCEPTED** (R1) | `535b19a` → `d430539` → `85e32fe` |
| **Phase 3** | Native LCOS / Devuan Linux C11 + ABI-pinned SDL2 90's Edition + 3-way parity gate | Sol 6.2 High: `P3-A1..P3-A9` folded (`4420988`) | Rejected Pass 1 (`B1–B4`) → Remediated (`6a5db96`) → **ACCEPTED** (R1) + Live LCOS 1.0.2 VM verification | `4420988` → `8d9cd59` → `6a5db96` → `6b7cffc` |
| **Live Playtest** | Human gameplay UX feedback on LCOS: added **Next Card >>** button, highlighted **Next** action, & `Enter`/`Space` advance after solve | — | Unit + ASan/UBSan + live LCOS `SDL 2.32.4` smoke verified | `2db91d1` |

---

## 4. Real Defects Caught by Independent Review (and Human Playtesting)

Independent review exists precisely because capable implementation models still ship subtle edge-case bugs. Here is every real blocking defect Opus 5.5 High caught and forced to be fixed before acceptance:

### Phase 1 (WebSocket Server & Docker) — Pass 1 Rejected, Fixed in `78dd368`
- **`B1` (Unbounded Seat Growth):** Reconnecting or churning guests in a room could grow the seat map without a hard cap. Fixed with a strict `16`-seat maximum per room.
- **`B2` (Host Handover on Dual Sleep):** When both mobile clients slept simultaneously, host ownership could fail to transfer cleanly upon resume. Fixed with deterministic host handover and reconnect window tracking.
- **`B3` (Single-IP Room Exhaustion):** One IP address could exhaust the global room cap. Fixed with per-IP room creation caps and immediate empty-room eviction.

### Phase 2 (Native Apple SwiftUI) — Pass 1 Rejected, Fixed in `d430539`
- **`B1` (Blitz Deadline Skip Drift):** Rapid skips during Timed Blitz subtly shifted the countdown anchor. Fixed so the Blitz deadline stays strictly anchored across skips while still honoring modal pauses.
- **`B2` (Bot Pause/Resume Freeze):** Opening a sheet/modal while a bot was mid-think could stall its resume timer. Fixed with bitmask-aware pause/resume accounting.
- **`B3` (Hidden-Mode Phantom Bot Losses):** Switching modes while a bot task was in flight could record a phantom loss on the background hand. Fixed via monotonic generation guards and mode-switch pausing.
- **`B4` (`⌘H` macOS Hide Shortcut Clash):** Binding Hint to `⌘H` conflicted with macOS's system-wide *Hide Window* shortcut. Rebound to `⌘⇧H`.

### Phase 3 (Native LCOS C11 + SDL2) — Pass 1 Rejected, Fixed in `6a5db96`
- **`B1` (Embedded NUL `\u0000` in CLI JSON Strings):** A `\u0000` escape inside a JSON string could truncate C strings silently in the parity CLI. Fixed by explicitly rejecting embedded NULs during JSON decoding.
- **`B2` (Unbounded JSON / Expression AST Recursion):** Deeply nested JSON arrays/objects or parenthesized expressions could trigger stack overflow (`SIGSEGV`). Fixed with explicit recursion depth caps verified under ASan/UBSan.
- **`B3` (Missing `generation_id++` on Card Load & Reset):** Stale timer/bot callbacks could match an earlier hand state after reset. Fixed by bumping `generation_id` on every card load and `reset_hand`.
- **`B4` (Incomplete Huffman Trees in Pure-C PNG Inflater):** A malformed deflate stream with an under-subscribed dynamic Huffman tree could pass validation. Fixed by enforcing strict Kraft-sum completeness and extending the `10,000`-input CRC-aware fuzzer.

### Live Human Playtesting on LCOS — Fixed in `2db91d1`
- While playing Better24 live inside the LCOS VM, Lee spotted an immediate usability gap that automated tests didn't catch: after solving a card in Solo mode, the button still read **`Skip`** with no obvious **`Next`** control. Added a green-highlighted **`Next Card >>`** button, dynamic **`Skip` → `Next`** button label, and **`Enter`/`Space`** advance with a regression test (`test_solo_next_card_after_solve`).

---

## 5. By the Numbers (`main`)

- **Original code:** ~`27,092` lines of application & engine source across TypeScript (`packages/engine`: `2,236`, `web`: `3,650`, `server`: `2,356`), Swift 6 (`Better24Engine`: `2,892`, `Better24App`: `5,307`), and C11 (`linux/src`: `10,651`), plus automated test suites and verification harnesses.
- **Exhaustive Classic `1–9` audit:** `495` hands (`186` 1-dot, `195` 2-dot, `23` 3-dot, `91` unsolvable), `1,297` canonical solutions, `3,801,600` expression trees audited, `0` formatter failures.
- **3-way cross-language parity (`TS` vs `Swift 6` vs `C11`):** `208` baseline vectors + `31` bot replays = **`0` diffs**.
- **Linux LCOS binary:** `144 KB` stripped `x86_64` ELF64 (`GLIBC <= 2.29`), `2.1 MB` bit-for-bit reproducible release tarball (`14` files), `0` memory leaks under ASan/UBSan & macOS `leaks`, `10,000`-input PNG fuzz pass, live-verified on `LCOS 1.0.2 (excalibur)` with `SDL 2.32.4`.

---

## 6. Honest Disclosure of Verification Scope

- **Live-verified end-to-end:**
  - Mathematical 3-way parity (`TypeScript`, `Swift 6`, `C11`)
  - Web PWA + hardened Docker multiplayer service running live on Linux (`UID 10001`, `read_only`, `cap_drop: ALL`)
  - Native LCOS `x86_64` binary running live inside **LCOS 1.0.2 XFCE** (`SDL 2.32.4`, headless smoke, interactive gameplay, deck switching, Next Card advance, and atomic XDG INI persistence across relaunch)
  - Native Apple builds & `XCTest` suites passing on `macOS arm64` (Debug + Release) and iOS/iPadOS Simulators (`iPhone 17 Pro`, `iPad mini`)
- **Not yet executed:**
  - Code-signed installation onto physical iPhone/iPad hardware and Apple App Store Connect submission review.
  - Bare-metal multi-distro Linux desktop testing beyond `LCOS 1.0.2` (compatibility to Devuan Chimaera `glibc 2.31` / `SDL 2.0.14` is verified via ELF ABI and struct-offset audits, not yet booted on a physical Chimaera install).
