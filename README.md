# Better24

**The classic mental-math 24 card game — built from scratch on a shared exact-rational mathematical engine across three native-feel platforms: Smartphone Web PWA + Self-Hosted Docker Multiplayer, 100% Offline Apple (`iPhone`, `iPad` 4-Sided Tabletop, Apple Silicon `Mac`), and a 90's-Era Native C11 + SDL2 Edition for *The Lunduke Computer Operating System* (Devuan Linux).**

Every platform runs an independent, zero-dependency implementation of the same canonical mathematical contract (**TypeScript**, **Swift 6**, and **C11**), continuously cross-verified with **0 behavioral differences** across all `495` classic 4-card combinations (`1,297` canonical solutions, `3,801,600` expression trees audited) and `239` deterministic parity & bot replay vectors.

Licensed under the **Apache License, Version 2.0** — 100% original code and original NanoBanana 3 card artwork.

---

## Screenshots

### Native Linux — Built for *The Lunduke Computer Operating System* (LCOS 1.0.2 / Devuan 90's Chrome)
*Unofficial community build targeting The Lunduke Computer Operating System (Devuan-based, `systemd`-free, classic 1990s desktop look and feel; not affiliated with or officially endorsed by The Lunduke Journal). Verified live on LCOS 1.0.2 XFCE (`SDL 2.32.4`).*

| Live on LCOS 1.0.2 — *Classic Linen* Deck | Live on LCOS 1.0.2 — *Retro 90's Desktop* (Mid-Solve + Hint) |
|---|---|
| ![Better24 live on LCOS with Classic Linen deck](docs/images/lcos-live-classic-linen.png) | ![Better24 live on LCOS with Retro 90's Desktop deck, merged tile, and tournament hint](docs/images/lcos-live-retro90s-play.png) |

| Accessible Red 6/9 + Color-Independent Underlines | *Midnight Art Deco* Deck & Navy Felt |
|---|---|
| ![Better24 live on LCOS showing red 6s with underlines](docs/images/lcos-live-red6-underline.png) | ![Better24 Midnight Art Deco deck on Navy felt](docs/images/lcos-midnight-deco.png) |

| Playing Cards Mode (A–10 / A–K) | 4-Player Local Keyboard Buzzer (`Q / P / Z / M`) |
|---|---|
| ![Better24 Playing Cards mode on LCOS](docs/images/lcos-playing-cards.png) | ![Better24 4-Player Local Buzzer mode on LCOS](docs/images/lcos-4p-buzzer.png) |

---

## Why Better24 Exists

Most digital implementations of the 24 card game either use floating-point math (breaking tricky fractional solutions like $8 \div (3 - 8 \div 3) = 24$), require clunky parenthesis typing on a phone, or bundle ads, accounts, and cloud tracking.

Better24 is engineered around four principles:

1. **Progressive Tile Merging:** Tap a number tile, an operator (`+`, `−`, `×`, `÷`), and a second tile to merge them into a single exact rational tile (displaying fractions like `8/3` and `1/3` cleanly) — or type full equations directly via `Ctrl+E` / `⌘E`.
2. **Exact-Rational Truth Across Three Languages:** Instead of forcing a WebView onto every OS, Better24 establishes one canonical mathematical specification ([`docs/ENGINE-CONTRACT.md`](docs/ENGINE-CONTRACT.md)) and implements it natively in **TypeScript**, **Swift 6**, and **C11**, gated by a permanent 3-way parity harness (`0` diffs).
3. **Original Commissioned Card Artwork & WCAG 2.2 AA Accessibility:** Four selectable NanoBanana 3 decks (`Classic Linen`, `Midnight Art Deco`, `Retro 90's Desktop`, `Botanical Salon`) defined in a shared manifest ([`assets/decks/manifest.json`](assets/decks/manifest.json)). Every deck is pixel-audited for WCAG 2.2 AA contrast (`>= 4.5:1` numerals, `>= 3.0:1` geometric diamond difficulty pips) and pairs red `6`/`9` orientation styling with a **color-independent baseline underline**.
4. **Right Delivery Model per Platform:**
   - **Web PWA + Docker (`web/`, `server/`, `docker/`):** Smartphone-first progressive web app + hardened Node 24 WebSocket server (`UID 10001`, `read_only: true`, `cap_drop: ALL`, `no-new-privileges`, zero host mounts) for **real-time "With Friends" multiplayer** (*Tournament Claim-and-Lock* and *Simultaneous Race*).
   - **Apple Multiplatform (`apple/`):** **100% offline** native SwiftUI app (`iPhone`, dedicated `iPad` landscape/portrait + **4-sided rotated tabletop multiplayer**, and native Apple Silicon `Mac`) with zero accounts, zero tracking, zero network entitlements, and `PrivacyInfo.xcprivacy`.
   - **The Lunduke Computer Operating System / Devuan Linux (`linux/`):** **100% offline** `144 KB` stripped C11 `x86_64` ELF64 with authentic 1990s `#C0C0C0`/`#000080` beveled chrome, `#008080` 95 Desktop Teal felt, built-in 8×16 VGA bitmap font, zero-dependency pure-C PNG codec, and dynamic `dlopen("libSDL2-2.0.so.0")` (`>= 2.0.14`). **Zero `systemd`, zero GTK, zero Qt, zero Electron, zero vendored C libraries.**

---

## Supported Platforms & Verification Status

| Platform | Implementation | Runtime Dependencies | Network / Privacy | Verification Status |
|---|---|---|---|---|
| **Web PWA + Self-Hosted Docker** | TypeScript + Vite PWA + Node 24 / `ws` server | `node:24-alpine`, `ws` (MIT) | Optional LAN/self-hosted WebSocket rooms; zero accounts or tracking | Unit, integration, WS abuse/race tests, and hardened Docker + nginx reverse-proxy audit passing; verified live in Docker on Linux |
| **Apple (`iPhone`, `iPad`, Apple Silicon `Mac`)** | Native Swift 6 + SwiftUI (`Better24App`) | Apple system frameworks only | **100% offline** (`0` network entitlements) | `xcodebuild` Debug + Release builds & `XCTest` passing on iOS Simulator (`iPhone 17 Pro`, `iPad mini`) and native `macOS arm64`; physical device App Store signing not yet run |
| **The Lunduke Computer Operating System / Devuan Linux (`x86_64`)** | Pure C11 + ABI-pinned `dlopen` SDL2 + pure-C PNG + 8×16 VGA font | `libc` (`<= GLIBC 2.29`), `libm`, `libdl`, `libpthread`, `libSDL2-2.0.so.0` (`>= 2.0.14`) | **100% offline** (atomic XDG INI local only) | **Live-verified on LCOS 1.0.2 XFCE (`SDL 2.32.4`)**: headless smoke, live desktop gameplay, deck switching, Next Card advance, and XDG persistence across relaunch + ASan/UBSan + 10k PNG fuzz |

---

## Quick Start

### 1. The Lunduke Computer Operating System / Devuan Linux (`x86_64`)
**From the portable tarball (`make linux`):**
```bash
sudo apt install libsdl2-2.0-0
mkdir -p ~/.local/opt/better24
tar -xzf Better24-linux-x86_64.tar.gz --strip-components=1 -C ~/.local/opt/better24
~/.local/opt/better24/Better24
```
**Or build natively from source directly on LCOS / Devuan:**
```bash
sudo apt install build-essential libsdl2-dev
make linux-native
./build/Better24-native
```

### 2. Web PWA + Self-Hosted Docker Multiplayer
```bash
docker compose -f docker/docker-compose.yml up -d --build
# Open http://127.0.0.1:8024
```
*(For LAN access, set `ALLOWED_HOSTS`, `ALLOWED_ORIGINS`, and port binding via environment overrides — see [USER-GUIDE.md](USER-GUIDE.md#web-pwa--self-hosted-docker).)*

### 3. Apple (`iPhone`, `iPad`, Apple Silicon `Mac`)
```bash
# Run Swift 6 math engine unit tests
cd apple/Better24Engine && swift test

# Open native SwiftUI project in Xcode (or generate via xcodegen)
cd ../Better24App && open Better24App.xcodeproj
```

---

## Documentation

| Document | Contents |
|---|---|
| [**`USER-GUIDE.md`**](USER-GUIDE.md) | Installation, rules of 24, tile merging, all game modes, 4 NanoBanana 3 decks, accessibility, and keyboard shortcuts across all 3 platforms |
| [**`DEVELOPER-GUIDE.md`**](DEVELOPER-GUIDE.md) | Multi-platform architecture, building & testing TS/Swift/C11/Docker, security hardening, and adding new card decks |
| [**`MATH-ENGINE.md`**](MATH-ENGINE.md) | Deep dive into exact-rational arithmetic, exhaustive 495-hand solver, canonicalization, difficulty/drift model, tournament hints, and 3-way parity |
| [**`AI-DEVELOPMENT.md`**](AI-DEVELOPMENT.md) | How Better24 was built with the AI Employee Factory — parallel engineering workers, NanoBanana 3 art department, real review defects caught & fixed |
| [**`THIRD-PARTY-NOTICES.md`**](THIRD-PARTY-NOTICES.md) | Complete Apache-2.0 license audit, runtime/dev dependency inventory, and trademark disclaimers |
| [**`CONTRIBUTING.md`**](CONTRIBUTING.md) | Contribution standards, 3-way parity gate, offline & security invariants, and WCAG 2.2 AA deck requirements |
| [**`LICENSE`**](LICENSE) | Apache License, Version 2.0 |
| [`docs/ENGINE-CONTRACT.md`](docs/ENGINE-CONTRACT.md) | Normative mathematical & protocol specification shared by TypeScript, Swift 6, and C11 |
| [`docs/ROADMAP.md`](docs/ROADMAP.md) | Full phased milestone ledger (Phases 0–3, all accepted) |

---

## License & Attribution

Better24 is licensed under the **[Apache License, Version 2.0](LICENSE)**. All source code, documentation, and NanoBanana 3 card artwork in this repository are original works.

*Better24 is an independent implementation of classic 4-number mental arithmetic puzzles and is not affiliated with, sponsored by, or endorsed by Suntex International Inc. (the 24® Game) or The Lunduke Journal.*
