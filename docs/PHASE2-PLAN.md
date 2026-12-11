# Better24 — Phase 2 Implementation Plan: Native Apple App (SwiftUI: iPhone, iPad Tabletop & Apple Silicon Mac)

**Author / Planner:** Chief of Staff (Gemini 4 Neon High)  
**Supervisor:** Sol 6.2 High (`APPROVED_WITH_AMENDMENTS`, session `01a263a8-e6e6-7502-9646-7a1509fabf0e` — all 5 Phase 2 amendments `P2-A1..P2-A5` incorporated)  
**Implementation:** Gemini 4 Hydrogen High (Workstream B — parallel worker)  
**Independent Reviewer:** Opus 5.5 High  
**Repository:** Better24 (`main`)  
**License:** Apache License, Version 2.0 (`LICENSE`)

---

## 1. Strict File Ownership & Native Destinations (`P1-A1`, `P2-A1`)

- **Owned paths for Phase 2 (`phase2/apple-swiftui`):**
  - `apple/Better24App/**` (including `project.yml`, `Sources/`, `Tests/`, `UITests/`, `Resources/`, `PrivacyInfo.xcprivacy`, `verify_apple_app.sh`) and `docs/PHASE2-REPORT.md`.
- **Forbidden paths for Phase 2:** NEVER edit `apple/Better24Engine/`, `assets/decks/`, `packages/`, `web/`, `server/`, `docker/`, or root `Makefile`.
- **XcodeGen Multiplatform Configuration (`apple/Better24App/project.yml`):**
  - Use XcodeGen `supportedDestinations: [iOS, macOS]` with `TARGETED_DEVICE_FAMILY: "1,2"` (iPhone + iPad), `IPHONEOS_DEPLOYMENT_TARGET: "17.0"`, `MACOSX_DEPLOYMENT_TARGET: "14.0"`, `SWIFT_VERSION: "6.0"`, strict concurrency enabled, zero third-party packages.
  - Link local Swift Package `../Better24Engine` (`product: Better24Engine`).
  - Provide shared schemes (`Better24`) with explicit **Unit Test (`Better24AppTests`)** and **UI Test (`Better24AppUITests`)** targets.
  - Guard all UIKit (`#if os(iOS)`) and AppKit (`#if os(macOS)`) code cleanly; scope `CODE_SIGN_IDENTITY: "-"` (ad-hoc signing) strictly to local builds so release/App Store signing stays clean.
  - Copy the shared NanoBanana 3 `assets/decks/manifest.json`, 4 deck image pairs (`linen-classic`, `midnight-deco`, `retro-90s`, `botanical-salon`), and `assets/icon/app-icon-1024.png` into `apple/Better24App/` resources/Asset Catalog cleanly during project setup/build (rejecting missing deck assets at build time, falling back safely to `linen-classic` if a saved deck ID is removed).

---

## 2. Swift 6 Concurrency, Actor Isolation & Timers (`P2-A2`)

- Isolate `SoloGameStore` and `TabletopStore` cleanly on **`@MainActor`**.
- Move heavy solver / 495-hand catalog preparation OFF the main actor (background `Task.detached` / nonisolated helper) exchanging strictly **`Sendable`** value types across actor boundaries — zero UI hitches on startup or deal!
- Use an **injectable monotonic clock protocol** (`MonotonicClock: Sendable`, backed by `ContinuousClock` in production and a controllable fake clock in unit tests) so Blitz deadlines, bot claim timers, and tabletop shot clocks are 100% deterministic and testable without flaky sleeps!
- Explicitly cancel and invalidate stale bot, claim, and Blitz `Task`s via monotonic `generationID` tokens on New Deal, Rematch, Mode Switch, and `scenePhase` background/resume transitions.
- Define and unit-test exact behavior for:
  - Exact deadline tie (`now == deadline` expires deterministically),
  - Stale bot callback firing after Reset/New Deal (ignored cleanly),
  - App background/suspension & resume (pauses/reconciles timers cleanly without bogus instant-loss corruption).

---

## 3. 100% Offline App-Store-Ready Architecture & Privacy (`P2-A3`)

- **Zero network calls, zero `URLSession`, zero `WebSocket`, zero third-party SDKs, zero analytics/tracking, zero iCloud sync, zero ads.**
- **Atomic, Versioned, Bounded Local Persistence (`LocalPersistenceStore.swift`):**
  - Stores user preferences (deck theme, table style, last game mode), bounded recent game history (e.g., max `500` records), and anonymous solve-time telemetry records (`SolveRecord` from `Better24Engine`) in an Application Support JSON file (`schemaVersion: 1`) written atomically (`.atomic`) with strict size bounds and automatic recovery from corrupt/truncated/older-schema files!
  - Include **`PrivacyInfo.xcprivacy`** declaring `NSPrivacyTracking = false`, empty `NSPrivacyCollectedDataTypes`, and `NSPrivacyAccessedAPICategoryUserDefaults` (`CA92.1`) if `UserDefaults` / `@AppStorage` is used.
- Automated source & entitlement audit verifying zero network/tracking APIs, zero network client entitlements on signed binaries (`codesign -d --entitlements`), and `otool -L` confirming Apple system frameworks only on macOS `.app`.

---

## 4. Tailored Multi-Device Experience (`P2-A4`)

### 4.1 iPhone (Portrait-Optimized)
- Crisp, thumb-friendly single-column layout: compact top bar (mode/deck/stats), central square card (or 4 playing cards) with quadrant numerals, **red + underlined 6s/9s** (color-independent orientation cue, WCAG 2.2 `>= 4.5:1`), geometric diamond difficulty pips (`>= 3.0:1`), interactive 4-tile merging tray, large tactile `+ − × ÷` operator bar, Undo/Reset/Hint controls, and native `UIImpactFeedbackGenerator` haptics.
- Supports Solo Deck Run (Classic `1–9` & Playing Cards `A–10`/`A–K` including *"No Solution"* claim), Timed Blitz (3-min sprint + Daily 10-Card Seed), vs. Non-LLM Bots (`Easy/Medium/Hard/Master`), and compact Stats/History sheet.

### 4.2 Dedicated iPad Experience (Landscape, Portrait & Signature 4-Sided Tabletop)
- **NOT a stretched iPhone UI:**
  - **Landscape Split Workspace:** Generous 2-column layout — oversized tactile card & tile-merging stage on the left, live reduction history, quick deck/theme switcher, progressive hint card, and expanded per-tier statistics/empirical difficulty drift panel on the right.
  - **Portrait & Narrow Split-View Fallback:** Clean adaptive layout tested specifically on `iPad mini (A17 Pro)` in both landscape and portrait orientations.
  - **Signature 4-Sided Rotated Tabletop Multiplayer (`PadTabletopView.swift`):**
    - Configurable **2, 3, or 4 seated players** around a flat iPad.
    - Central square 4-number card with quadrant-rotated numerals (`0° / 90° / 180° / 270°`) and difficulty pips.
    - Edge-mounted player claim stations rotated toward each edge (**Bottom `0°`**, **Top `180°`**, **Left `90°`**, **Right `270°`**), each displaying player name, live dot score, claim status/lockout badge, and large touch-aligned Claim button!
    - When a seat claims the card, the shot clock (`15s`) starts and a **rotated active-solver tile-merging pad** appears oriented directly toward that seated player with verified hit-target alignment, readable typography, and VoiceOver/accessibility identifiers!
    - Full round lifecycle: claim -> solve (award 1/2/3 pips) OR forfeit/timeout (lock out seat, re-open card to remaining eligible seats) -> all-forfeit reveal -> end-of-deck/target winner celebration & instant Rematch!

### 4.3 Native Apple Silicon Mac Experience
- Builds and runs natively on `arm64` macOS (`-sdk macosx`) with the full iPad-class landscape workspace + Tabletop mode.
- Native macOS menu bar commands (`Cmd+N` New Deal, `Cmd+Z` Undo, `Cmd+R` Reset, `Cmd+H` Hint, `Cmd+1..4` Deck switching).
- Full hardware keyboard shortcuts (on both Mac and iPad with hardware keyboard):
  - `1–4` select active tiles, `+ - * /` operators, `Backspace`/`Delete` undo, `Escape` clear selection, `Q / P / Z / M` tabletop player buzzers (with key-repeat suppression, disabled cleanly while a text field has focus, and safe against simultaneous touch/click contention!).

---

## 5. Real Multi-Device Verification & Screenshot Gates (`P2-A5`)

`apple/Better24App/verify_apple_app.sh` (keeping all scripts & outputs inside Phase 2's owned paths + gitignored `build/smoke-apple/`):
1. **Preflight:** Verify `xcodegen`, `xcodebuild`, `iPhone 17 Pro`, and `iPad mini (A17 Pro)` simulator availability and record exact runtime versions and simulator UDIDs.
2. **Generate & Audit:** Run `xcodegen generate`, verify effective `iphoneos`, `iphonesimulator`, and `macosx` build settings (`IPHONEOS_DEPLOYMENT_TARGET=17.0`, `MACOSX_DEPLOYMENT_TARGET=14.0`, `SWIFT_VERSION=6.0`), verify all 4 NanoBanana 3 decks + `PrivacyInfo.xcprivacy` are bundled, verify zero network/tracking imports or entitlements.
3. **Executable Unit & UI Tests (`.xcresult` retained in `build/smoke-apple/`):**
   - `xcodebuild test` on **`iPhone 17 Pro` simulator** (0 failures, 0 warnings).
   - `xcodebuild test` on **`iPad mini (A17 Pro)` simulator** (0 failures, 0 warnings — exercising portrait, landscape split, 2/3/4-seat rotated tabletop claim/forfeit/solve/rematch, and accessibility hit targets).
   - `xcodebuild test` on **native `macOS (arm64)`** (0 failures, 0 warnings — exercising keyboard shortcuts, repeat suppression, offline persistence & corrupt-file recovery, exact clock deadline ties, stale bot callback after reset, and background/resume!).
4. **Real Booted Launches & Screenshots (`build/smoke-apple/`):**
   - Boot `iPhone 17 Pro` simulator, install & launch `Better24`, capture `iphone_solo.png` (and verify fresh deal -> solve -> theme switch -> relaunch offline persistence).
   - Boot `iPad mini (A17 Pro)` simulator, install & launch `Better24`, capture:
     - `ipad_portrait.png`
     - `ipad_landscape.png`
     - `ipad_tabletop_4p.png` (4-sided rotated tabletop)
     - `ipad_tabletop_active_solve.png` (rotated station actively solving!)
     - `ipad_midnight_deco.png` (dark Art Deco deck contrast check)
   - Build & launch native **`arm64` `Better24.app`** on this Mac (`otool -L` system frameworks only; exercise launch, menu/resize/offline persistence cleanly; capture `macos_app.png`).
5. **Honest Environmental Disclosure (`docs/PHASE2-REPORT.md`):**
   - Explicitly record that physical iPhone/iPad device playtesting and Apple Developer / App Store distribution signing remain pending until Lee signs with an Apple Developer account.
