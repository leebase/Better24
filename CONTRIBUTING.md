# Contributing to Better24

Contributions are welcome! Better24 is licensed under the **[Apache License, Version 2.0](LICENSE)**, and all contributions are accepted under the same license.

---

## Non-Negotiable Invariants

Before opening a pull request, please make sure your change preserves these architectural invariants:

1. **3-Way Mathematical Parity (`0` diffs):**
   - Any change to solver behavior, canonicalization, difficulty scoring, hint generation, SplitMix64 dealing, bot logic, or telemetry summarization **must** be updated in [`docs/ENGINE-CONTRACT.md`](docs/ENGINE-CONTRACT.md) and implemented identically across **all three engines** (`packages/engine`, `apple/Better24Engine`, and `linux/src/b24_engine.{h,c}`).
   - `make test-all` (including `make test-parity`) must pass with **0 diffs**.
2. **Zero External Dependencies in All Three Engines:**
   - Do not add runtime npm packages to `packages/engine`, SwiftPM dependencies to `apple/Better24Engine`, or external C libraries to `linux/src`.
3. **100% Offline Guarantee on Apple & LCOS Linux:**
   - Neither `apple/Better24App` nor `linux/` may make network calls, embed analytics SDKs, or require accounts.
4. **Docker & Server Security Posture:**
   - Preserve unprivileged `UID 10001`, `read_only: true`, `cap_drop: [ALL]`, strict `Host`/`Origin` allowlists, CIDR-gated proxy header handling, authoritative server-side move validation, and bounded memory/seat/room caps.
   - Verify with `make test-server` and `make test-docker`.
5. **WCAG 2.2 AA Accessibility & Deck Manifest Standards:**
   - Every card deck in `assets/decks/manifest.json` must pass `cd web && npm run check-decks` (`>= 4.5:1` numeral & red 6/9 contrast, `>= 3.0:1` diamond pip contrast) and preserve color-independent baseline underlines on `6` and `9`.
6. **LCOS / Devuan Linux Portability:**
   - Keep the Linux `x86_64` release binary within `GLIBC <= 2.31`, zero `RPATH`/`RUNPATH`, zero host paths, dynamic `dlopen("libSDL2-2.0.so.0")` (`>= 2.0.14` ABI), and bit-for-bit reproducible tarballs (`make test-linux`, `make test-linux-png`, `make test-linux-ui`).
7. **Clean Apache-2.0 Licensing:**
   - Do not introduce GPL, LGPL, AGPL, or proprietary assets/code. Update [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md) if any build/dev tool dependency changes.

---

## Verification Checklist Before Submitting a PR

```bash
# 1. Core 3-way engine parity & unit tests
make test-all

# 2. Web PWA & multiplayer server
make build-web && make test-web && make test-server

# 3. Native Linux ELF64, ASan/UBSan, PNG fuzz, UI smoke & reproducible tarball
make test-linux && make test-linux-png && make test-linux-ui

# 4. (Optional if Docker is installed) Hardened container security suite
make test-docker
```

For Apple changes, also run `swift test` in `apple/Better24Engine` and `xcodebuild test` in `apple/Better24App`.
