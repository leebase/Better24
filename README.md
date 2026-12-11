# Better24

An original, cross-device **Make 24** arithmetic card game built around a single verified exact-rational mathematical engine (`0`-diff parity across TypeScript and Swift 6) and **4 original NanoBanana 3 card deck themes** — cleanly separating game content, game mechanics, and visual presentation.

- **Web PWA + Real-Time "With Friends" Multiplayer (`web/`, `server/`, `docker/`):** Smartphone-friendly tile-merging web app served from an isolated, hardened Docker container (ready for `192.168.8.10` Beelink Linux), supporting Solo Deck Run, Timed Blitz, Daily 10-Card Seed, vs. Non-LLM Computer Bots, Same-Device 4-Corner Tabletop Buzzer, and real-time WebSocket rooms (*Tournament Claim-and-Lock* and *Simultaneous Race* configurable per room).
- **Native Apple App (`apple/Better24App/`):** 100% offline, zero-network, App-Store-ready SwiftUI Multiplatform app delivering a portrait **iPhone** layout, a dedicated **iPad** landscape/portrait workspace with **signature 4-sided rotated tabletop multiplayer**, and a native **Apple Silicon Mac** app with menu commands & keyboard shortcuts.

Licensed under the **[Apache License, Version 2.0](LICENSE)** (original code, original card artwork, and original difficulty markings).

---

## Original Card Decks (`assets/decks/manifest.json`)
All four selectable decks were generated as original artwork with **Google NanoBanana 3**, audited pixel-by-pixel for WCAG 2.2 AA contrast (`>= 4.5:1` numerals & red 6/9 accents, `>= 3.0:1` geometric diamond difficulty pips) with color-independent bottom underlines on every `6` and `9`:
1. **Classic Linen** — Warm cotton linen with antique brass filigree
2. **Midnight Art Deco** — Obsidian navy matte with 1920s champagne gold
3. **Retro 90's Desktop** — Crisp 1995 beveled frame and classic `#008080` desktop teal
4. **Botanical Salon** — Archival cream paper with copperplate-engraved olive and terracotta

---

## Quick Start

### Engine & Cross-Language Parity (TypeScript + Swift 6)
```bash
npm ci --prefix packages/engine
make test-all          # TS tests + Swift 6 tests + 196-vector Python parity & completeness oracle (0 diffs)
```

### Web PWA + Hardened Docker Multiplayer Service
```bash
npm ci --prefix web && npm ci --prefix server
make build-web && make test-web && make test-server
make test-docker       # Builds & audits hardened container (UID 10001, read-only rootfs, zero mounts, live WS + Nginx proxy)

# Run locally via hardened Docker Compose (http://127.0.0.1:8024):
docker compose -f docker/docker-compose.yml up --build
```

### Native Apple App (iPhone, iPad Tabletop & Apple Silicon Mac)
```bash
# Run full multi-device build, Release security audit, simulator tests & native Mac app verification:
bash apple/Better24App/verify_apple_app.sh

# Or open directly in Xcode:
open apple/Better24App/Better24.xcodeproj
```

---

## Documentation & Phase Reports
- [docs/ROADMAP.md](docs/ROADMAP.md) — Completed Phase 0–2 roadmap
- [docs/ENGINE-CONTRACT.md](docs/ENGINE-CONTRACT.md) — Exact rational math, signed canonicalization, 5-factor difficulty, reducer, parser, hints, bots & telemetry contract
- [docs/PHASE0-REPORT.md](docs/PHASE0-REPORT.md) — Phase 0: TS + Swift 6 math engines & 495-hand parity oracle
- [docs/PHASE1-REPORT.md](docs/PHASE1-REPORT.md) — Phase 1: Web PWA, hardened WebSocket server, Docker security audit & `.10` rollout checklist
- [docs/PHASE2-REPORT.md](docs/PHASE2-REPORT.md) — Phase 2: Native SwiftUI iPhone / iPad 4-sided tabletop / Apple Silicon Mac app & pending physical-device/App Store signing checklist
