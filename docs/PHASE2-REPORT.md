# Better24 — Phase 2 Verification & Architecture Report (Native Apple SwiftUI Multiplatform)

**Branch:** `phase2/apple-swiftui`  
**Owner Scope (`P1-A1`):** `apple/Better24App/**` and `docs/PHASE2-REPORT.md` only (zero edits to `apple/Better24Engine/`, `assets/`, `packages/`, `web/`, `server/`, `docker/`, or root `Makefile`).  
**Verification Script:** `apple/Better24App/verify_apple_app.sh`

---

## 1. Environment & Preflight Versions

- **Xcode:** Xcode 27.2 (Build version `27B52`)
- **XcodeGen:** `2.45.4`
- **Simulator 1:** `iPhone 17 Pro` — UDID `46FB3095-4200-409D-A8F2-50EDA4F730E0` (`com.apple.CoreSimulator.SimRuntime.iOS-26-5`)
- **Simulator 2:** `iPad mini (A17 Pro)` — UDID `2CC09CA3-C3F8-49AC-9312-E1DA9FB03960` (`com.apple.CoreSimulator.SimRuntime.iOS-26-5`)
- **Host Mac:** Apple Silicon (`arm64`) macOS

---

## 2. Multiplatform Architecture & Amendment Compliance

### `P2-A1`: XcodeGen Multiplatform Configuration & Bundled Assets
- `apple/Better24App/project.yml` defines a single multiplatform app target (`Better24`, `supportedDestinations: [iOS, macOS]`), unit test target (`Better24AppTests`), and UI test target (`Better24AppUITests`) under shared scheme `Better24`, linking local Swift Package `../Better24Engine` (`product: Better24Engine`) with zero remote packages.
- Effective build settings verified across `iphoneos`, `iphonesimulator`, and `macosx`:
  - `IPHONEOS_DEPLOYMENT_TARGET = 17.0`
  - `MACOSX_DEPLOYMENT_TARGET = 14.0`
  - `TARGETED_DEVICE_FAMILY = 1,2`
  - `SWIFT_VERSION = 6.0`
  - `SWIFT_STRICT_CONCURRENCY = complete`
  - `SWIFT_TREAT_WARNINGS_AS_ERRORS = YES`
  - Ad-hoc `CODE_SIGN_IDENTITY = "-"` scoped strictly to `Debug` local builds.
- `apple/Better24App/scripts/sync_assets.sh` runs as XcodeGen `preGenCommand`, validates all 4 NanoBanana 3 decks (`linen-classic`, `midnight-deco`, `retro-90s`, `botanical-salon`), `manifest.json`, and `app-icon-1024.png` (failing fast if any asset is missing), and populates `apple/Better24App/Resources/Decks/` + `Assets.xcassets` (`AppIcon.appiconset` + 8 deck face/back image sets). Unknown/removed saved deck IDs fall back safely to `linen-classic` via `DeckThemeCatalog.resolveDeck`.

### `P2-A2`: Swift 6 Strict Concurrency, Off-Main-Actor Solver & Injectable Monotonic Clock
- `SoloGameStore` and `TabletopStore` (plus `AppPreferencesStore`) are isolated on `@MainActor`.
- `BackgroundCatalogService` runs the 495-hand Classic catalog warm-up, deck deals (`dealClassicDeck`, `dealPlayingCardDeck`), non-LLM bot decisions (`simulateBotDecision`), hint computation (`getHint`), and telemetry summarization (`summarizeTelemetry`) off `@MainActor` inside `Task.detached`, passing strictly `Sendable` value types across actor boundaries.
- `MonotonicClock` (`SystemMonotonicClock` in production, lock-synchronized `FakeMonotonicClock` in unit tests) drives Blitz countdowns, bot claim/solve phases, and 15-second tabletop shot clocks.
- Monotonic `generationID` tokens cancel and invalidate stale deal, Blitz, bot, and auto-advance tasks on New Deal, Rematch, Mode Switch, and `scenePhase` background/resume transitions.

### `P2-A3`: 100% Offline Architecture, Privacy Manifest & Atomic Bounded Persistence
- Zero network calls, zero `URLSession`, zero `WebSocket`, zero `Network`/`CFNetwork`, zero analytics/ads, zero iCloud sync, zero third-party packages.
- `apple/Better24App/Resources/PrivacyInfo.xcprivacy` sets `NSPrivacyTracking = false`, empty `NSPrivacyCollectedDataTypes`, and `NSPrivacyAccessedAPICategoryUserDefaults` (`CA92.1`).
- `LocalPersistenceStore` reads and atomically writes (`.atomic`) versioned JSON (`schemaVersion: 1`) bounded to `500` game history records and `500` telemetry entries in Application Support (`Better24/better24-state-v1.json`), with automatic quarantine and recovery from corrupt, truncated, empty, or unsupported-schema JSON files.

### `P1-A8` & `P2-A4`: Tailored Multi-Device SwiftUI Experience
- **Card Rendering (`CardRendererView.swift`):** Classic `1–9` square cards with cardinal quadrant numerals (`0° / 90° / 180° / 270°`), red highlight **plus** color-independent bottom underline on `6` and `9` (`sixNineUnderline`), geometric diamond difficulty pips, and Playing Cards (`A–10`, `A–K`, crisp suits, guaranteed-solvable OR authentic unsolvable mode with *"No Solution"* claim).
- **Themes:** All 4 NanoBanana 3 decks (`Classic Linen`, `Midnight Art Deco`, `Retro 90's Desktop`, `Botanical Salon`) + `Modern Clean` (default) and `Retro Tabletop` felt surface toggle.
- **iPhone Portrait (`PhoneRootView.swift`):** Thumb-friendly portrait layout, interactive rational tile merging (`8 ÷ 3 -> 8/3 -> 1/3 -> 24`), `UIImpactFeedbackGenerator` / `UINotificationFeedbackGenerator` haptics, Solo Classic/A–10/A–K, Timed Blitz (3:00), Daily 10-Card Seed, vs. Non-LLM Bots (`Easy/Medium/Hard/Master`), progressive 3-tier hints, and Stats/History sheet.
- **Dedicated iPad Workspace (`PadWorkspaceView.swift` & `PadTabletopView.swift`):**
  - Landscape 2-column split workspace (card & tile stage left; live reduction steps, progressive hints, 4-deck + surface switcher, and local stats/empirical drift panel right), plus iPad portrait / narrow split-view inspector tabs.
  - Signature **2/3/4-Sided Rotated Tabletop** (`0°`, `90°`, `180°`, `270°`) around the central square card with geometry-swapped hit-test wrappers, `15s` shot clock, rotated active-solver tile-merging pad facing the claimed seat, single-seat lockout on forfeit/timeout with card re-open, all-forfeit reveal, target-score winner summary, and instant Rematch.
- **Native Apple Silicon Mac (`Better24App.swift` & `KeyboardHandlingModifier.swift`):** Roomy desktop workspace + Tabletop mode, native menu commands (`Cmd+N`, `Cmd+Z`, `Cmd+R`, `Cmd+H`, `Cmd+1..4`), and hardware keyboard shortcuts (`1–4`, `+ - * /`, `Backspace`, `Escape`, `Q/P/Z/M` buzzers) with `.onKeyPress(phases: .down)` key-repeat suppression and active text-field focus guard.

---

## 3. Verification Results (`verify_apple_app.sh`)

### Static Source, Entitlements & Linkage Audits
- **Offline source scan:** `0` references to `URLSession`, `URLRequest`, `WebSocket`, `NWConnection`, `Network`, `CFNetwork`, `AdSupport`, `AppTrackingTransparency`, or `CKContainer`.
- **Compiler warnings (`SWIFT_TREAT_WARNINGS_AS_ERRORS = YES`):** `0` Swift warnings across macOS and iOS builds.
- **`codesign -d --entitlements :- Better24.app` (macOS):** Confirms `com.apple.security.app-sandbox = true` and **zero** `com.apple.security.network.*` entitlements.
- **`otool -L Better24.app/Contents/MacOS/Better24`:**
  - `@rpath/Better24.debug.dylib`
  - `/usr/lib/libSystem.B.dylib`
  - (Zero third-party dynamic libraries.)

### Executable Unit & UI Test Runs
1. **`iPhone 17 Pro` (`46FB3095-4200-409D-A8F2-50EDA4F730E0`):**
   - `Better24AppTests`: **10 passed, 0 failed** (`0.097s`)
   - `Better24AppUITests`: **2 passed, 1 skipped (iPad-only tabletop test), 0 failed** (`23.996s`)
   - Retained `.xcresult`: `build/smoke-apple/Better24-iPhone17Pro.xcresult`
2. **`iPad mini (A17 Pro)` (`2CC09CA3-C3F8-49AC-9312-E1DA9FB03960`):**
   - `Better24AppTests`: **10 passed, 0 failed** (`0.078s`)
   - `Better24AppUITests`: **3 passed, 0 failed** (`64.016s`) — exercising portrait, landscape split, 2/3/4-seat rotated tabletop claim/forfeit/solve/rematch, and hit targets.
   - Retained `.xcresult`: `build/smoke-apple/Better24-iPadminiA17Pro.xcresult`
3. **Native `macOS (arm64)`:**
   - `Better24AppTests`: **10 passed, 0 failed** (`0.723s`) — covering deck manifest & fallback, 500-record persistence bound, corrupt/truncated/empty/old-schema recovery, Blitz exact deadline tie (`now == deadline`), background/resume reconciliation, stale bot callback after reset, fractional tile merging, tabletop shot-clock ties/forfeits/rematch, and keyboard repeat/text-focus suppression.
   - `Better24AppUITests`: **4 passed, 0 failed** (`62.519s`) — covering macOS menu commands (`Cmd+H`, `Cmd+2`), hardware keyboard solve (`3 / 1`, `2 - 1`, `2 / 1`), fractional tile merging, 2/3/4-seat tabletop, and screenshot capture.
   - Retained `.xcresult`: `build/smoke-apple/Better24-macOS-arm64.xcresult`

### Booted Simulator, Persistence & Native macOS Launches
- Booted `iPhone 17 Pro`, installed `Better24.app`, launched with `midnight-deco`, verified `Library/Application Support/Better24/better24-state-v1.json` written with `schemaVersion == 1` and `selectedDeckId == "midnight-deco"`, and relaunched cleanly to verify offline persistence.
- Built and launched native `arm64` `Better24.app` on macOS, verified active process execution, and terminated cleanly.
- Captured showcase screenshots in `build/smoke-apple/`:
  - `iphone_solo.png` & `iphone_solo_simctl_live.png`
  - `ipad_portrait.png`
  - `ipad_landscape.png`
  - `ipad_tabletop_4p.png`
  - `ipad_tabletop_active_solve.png`
  - `ipad_midnight_deco.png`
  - `macos_app.png`

---

## 4. Honest Environmental Disclosure

- All automated builds, unit tests, UI tests, persistence checks, and visual captures were executed on booted Xcode `iPhone 17 Pro` and `iPad mini (A17 Pro)` simulators (iOS `26.5`) and locally on Apple Silicon macOS (`arm64`) with ad-hoc (`-`) Debug signing.
- **Pending manual gates:** Physical iPhone and iPad hardware playtesting (multi-finger 4-player physical tabletop ergonomics and physical haptic feel) and Apple Developer / App Store distribution signing & provisioning remain pending until signed with an Apple Developer account.
