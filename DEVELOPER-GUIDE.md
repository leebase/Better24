# Better24 Developer Guide

This guide covers Better24's multi-platform architecture, build and test commands across all three target ecosystems (**TypeScript / Web / Docker**, **Swift 6 / Apple**, and **C11 / LCOS Linux**), security hardening invariants, and how to extend decks or modes.

---

## 1. Architecture Overview

Better24 deliberately avoids forcing a single cross-platform GUI toolkit onto incompatible targets. Instead, it uses a **Shared Behavioral Contract + Independent Native Implementations** architecture:

```
                 ┌───────────────────────────────────────────┐
                 │        docs/ENGINE-CONTRACT.md            │
                 │  Normative Exact-Rational Math, Solver,   │
                 │  Hints, SplitMix64 Deals, Bots, Telemetry │
                 └───────┬─────────────┬─────────────┬───────┘
                         │             │             │
              ┌──────────▼───┐   ┌─────▼───────┐   ┌─▼──────────┐
              │ TypeScript   │   │  Swift 6    │   │    C11     │
              │ packages/    │   │  apple/     │   │ linux/src/ │
              │ engine/      │   │  Better24   │   │ b24_engine │
              │ (0 deps)     │   │  Engine/    │   │ (0 deps)   │
              └──────┬───────┘   └─────┬───────┘   └─────┬──────┘
                     │                 │                 │
         ┌───────────┴───────────┐     │                 │
         ▼                       ▼     ▼                 ▼
   Web PWA (Vite)     Node 24 + ws   SwiftUI App      Native LCOS ELF64
   Smartphone UI      Docker Service iOS/iPadOS/Mac   SDL2 dlopen + 90s UI
                                     (100% offline)   (100% offline)
                     │                 │                 │
                     └─────────────────┴─────────────────┘
                                       │
                  Permanent 3-Way Differential Parity Gate
                (208 baseline vectors + 31 bot replays = 0 diffs)
```

### Shared Presentation Layer (`assets/decks/`)
Game presentation is decoupled from game logic via [`assets/decks/manifest.json`](assets/decks/manifest.json):
- Source artwork lives in `assets/decks/<deck-id>/{face,back}.jpg` (`768×768`) plus `assets/icon/app-icon-1024.jpg`.
- Web (`web/scripts/check-decks.mjs`), Apple (`apple/Better24App`), and Linux (`scripts/build_linux_decks.py`) all consume the same manifest and palette/WCAG contrast definitions.

### Repository Layout
```text
better24/
├── Makefile                    # Unified build, test, parity, Docker & Linux release targets
├── LICENSE                     # Apache License, Version 2.0
├── assets/
│   ├── decks/                  # manifest.json + 4 NanoBanana 3 decks (face/back)
│   └── icon/                   # 1024x1024 NanoBanana 3 app icon
├── docs/
│   ├── ENGINE-CONTRACT.md      # Normative math, solver, bot & telemetry contract
│   ├── ROADMAP.md              # Phased execution ledger (Phases 0–3)
│   ├── PHASE{0..3}-PLAN.md     # Sol-reviewed implementation plans
│   ├── PHASE{0..3}-REPORT.md   # Implementation & verification reports
│   └── images/                 # Documentation screenshots
├── packages/
│   └── engine/                 # Zero-dependency TypeScript canonical math engine
├── web/                        # Smartphone-first Vite PWA (offline-capable)
├── server/                     # Hardened Node 24 + ws authoritative multiplayer server
├── docker/                     # Hardened multi-stage Dockerfile + docker-compose.yml
├── apple/
│   ├── Better24Engine/         # Zero-dependency Swift 6 Package (SPM)
│   └── Better24App/            # Native SwiftUI app (iOS, iPadOS tabletop, macOS arm64)
├── linux/
│   ├── src/                    # Pure C11 engine, PNG codec, ABI-pinned SDL2 loader,
│   │                           # 8x16 VGA font, session manager, XDG INI, 90's UI
│   ├── Better24.desktop        # Freedesktop menu entry
│   └── README-LCOS.txt         # Bundled end-user Linux README
├── scripts/
│   └── build_linux_decks.py    # Stdlib-Python + djpeg exact box-filter PNG & tarball builder
└── tests/
    ├── parity.mjs              # 3-way (TS + Swift 6 + C11) differential parity oracle
    ├── check_linux_elf.py      # ELF64 ABI, GLIBC <= 2.31, RPATH & reproducible tarball audit
    ├── test_docker_security.py # Live hardened Docker + nginx reverse-proxy security suite
    ├── test_sdl2_abi.c         # SDL 2.0.14 struct offset & dlopen ABI check
    ├── test_linux_png.c        # PNG decoder unit tests + 10,000-input CRC-aware fuzzer
    ├── test_linux_session.c    # Blitz deadline, pause bitmask, buzzer & bot state tests
    └── test_linux_storage.c    # XDG INI atomic write, corrupt recovery & flock tests
```

---

## 2. Build Prerequisites

### macOS Development Host (Builds & Tests All Three Platforms)
- **Node.js `>= 24`** (TypeScript engine, Web PWA, Multiplayer server, parity runner)
- **Xcode / Swift 6** (Apple engine + iOS/iPadOS/macOS app)
- **Docker** (optional, for `make test-docker`)
- **Zig (`>= 0.13`)** (cross-compiles `x86_64-linux-gnu.2.31` ELF64 for LCOS/Devuan)
- **SDL2 (`brew install sdl2`)** (macOS host UI smoke & ABI tests)
- **`djpeg` (`brew install jpeg-turbo`)** + **Python 3** (regenerating 384×384 Linux PNG decks from `assets/decks/`)

### Directly on The Lunduke Computer Operating System / Devuan Linux
```bash
sudo apt install build-essential libsdl2-dev
# Optional if regenerating deck PNGs from assets/decks/*.jpg:
sudo apt install libjpeg-turbo-progs python3
```

---

## 3. Building & Testing Each Target

### Mathematical Engine & 3-Way Parity Gate
```bash
make test-ts        # TypeScript engine typecheck + unit tests
make test-swift     # Swift 6 engine unit tests (apple/Better24Engine)
make test-c-engine  # C11 engine + ASan/UBSan + CLI fuzz tests
make test-parity    # 3-way differential parity (TS vs Swift 6 vs C11): 208 vectors + 31 bot replays
make test-all       # Runs all of the above
```

### Web PWA, Multiplayer Server & Docker Security Suite
```bash
make build-web      # Validates deck manifest + WCAG contrast + Vite production bundle
make test-web       # Web unit & reducer tests
make test-server    # Server TypeScript build + WS protocol, race & abuse tests
make test-docker    # Builds hardened image, runs live container + nginx proxy security suite
```

### Apple Multiplatform (`iPhone`, `iPad`, Apple Silicon `Mac`)
```bash
cd apple/Better24Engine && swift test

cd ../Better24App
# Native macOS arm64 test & release build
xcodebuild -project Better24App.xcodeproj -scheme Better24App -destination 'platform=macOS,arch=arm64' test
xcodebuild -project Better24App.xcodeproj -scheme Better24App -configuration Release -destination 'platform=macOS,arch=arm64' build

# iOS / iPadOS Simulator test
xcodebuild -project Better24App.xcodeproj -scheme Better24App -destination 'platform=iOS Simulator,name=iPhone 17 Pro' test
```

### Native LCOS / Devuan Linux (`x86_64`)
```bash
# Cross-compile from macOS -> build/Better24-linux-x86_64.tar.gz
make linux

# Run full ELF64 ABI audit (GLIBC <= 2.31, no RPATH, zero host paths) + bit-for-bit reproducibility check
make test-linux

# Run C11 PNG codec + 10k ASan/UBSan fuzz, SDL2 ABI, session & XDG storage tests + headless smoke
make test-linux-png
make test-linux-ui

# Build natively directly on LCOS / Devuan Linux
make linux-native
```

---

## 4. Key Engineering Details

### 4.1 Security-By-Construction Docker Deployment (`docker/`)
The multiplayer service is designed to run isolated from host infrastructure:
- Multi-stage `node:24-alpine` build; runtime stage contains **only `ws`** (`npm ci --omit=dev`).
- Runs as unprivileged **`UID 10001:10001`**, `read_only: true`, `cap_drop: [ALL]`, `no-new-privileges:true`, `pids_limit: 128`, `mem_limit: 256m`, zero host volume mounts.
- Binds `127.0.0.1:8024` by default, enforces strict `Host` and `Origin` allowlists, CIDR-gated `X-Forwarded-For` parsing (`TRUST_PROXY`), per-IP room/socket rate limits, bounded seat maps (`<= 16` seats), empty-room eviction, and 60-second host reconnection handover.
- Every WebSocket move and expression is validated authoritatively server-side; zero PII is persisted.

### 4.2 Zero-Dependency Pure-C Linux Stack (`linux/src/`)
To ensure the LCOS / Devuan binary runs anywhere from Devuan Chimaera (`glibc 2.31`, `SDL 2.0.14`) to LCOS 1.0.2 (`glibc 2.41`, `SDL 2.32.4`) without extra packages:
- **Exact-rational C11 engine (`b24_engine.{h,c}`):** Guarded `__int128` arithmetic with overflow detection, strict depth-bounded recursive-descent parser (capped to prevent stack overflow), and explicit NUL-byte rejection in CLI JSON inputs.
- **Pure-C PNG codec (`b24_png.{h,c}`):** Bounded RFC 1950/1951 inflate with strict Huffman tree completeness checks and CRC-32 verification, fuzzed over `10,000` mutated inputs under ASan/UBSan.
- **ABI-pinned dynamic SDL2 loader (`b24_sdl2_loader.{h,c}`):** Loads `libSDL2-2.0.so.0` at runtime via `dlopen` using a verified SDL `2.0.14` struct layout (`tests/test_sdl2_abi.c`), eliminating hard linker version ties while preserving full hardware/software rendering fallback.
- **Embedded 8×16 VGA bitmap font (`b24_font8x16.h`):** Zero `SDL_ttf`, FreeType, or Fontconfig dependency; supports rotated tabletop glyphs (`0°/90°/180°/270°`) for all four sides of a card.
- **Atomic XDG storage (`b24_storage.{h,c}`):** `flock`-guarded atomic temp-file + `fsync` + `rename` writes to `~/.config/better24/Better24.ini`, bounded to 500 telemetry records with automatic corrupt-file recovery.

### 4.3 Adding a New Card Deck
Because presentation is driven by [`assets/decks/manifest.json`](assets/decks/manifest.json), adding a deck requires **zero engine changes**:
1. Place square `768×768` `face.jpg` and `back.jpg` artwork under `assets/decks/<your-deck-id>/`.
2. Add the deck entry and color palette to `assets/decks/manifest.json`.
3. Verify WCAG 2.2 AA contrast (`>= 4.5:1` primary & red 6/9 numerals, `>= 3.0:1` diamond pips):
   ```bash
   cd web && npm run check-decks
   ```
4. Regenerate Linux PNG assets and verify builds:
   ```bash
   make build-web && make linux && make test-linux-ui
   ```
