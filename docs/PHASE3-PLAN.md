# Better24 — Phase 3 Implementation Plan: Native Lunduke Computer Operating System (LCOS / Devuan Linux) Edition

**Author / Planner:** Chief of Staff (Gemini 4 Neon High)  
**Supervisor:** Sol 6.2 High (`APPROVED_WITH_AMENDMENTS`, session `01a266f3-716c-7d31-a043-885a6f10e663` — all 9 amendments `P3-A1..P3-A9` incorporated)  
**Implementation:** Gemini 4 Hydrogen High  
**Independent Reviewer:** Opus 5.5 High  
**Repository:** Better24 (`main`)  
**Target Environment (Live Verified):** `LCOS 1.0.2 (excalibur)` (`x86_64`, Linux `7.2.15-lunduke`, `glibc 2.41`, `libsdl2-2.0-0 2.32.4` pre-installed, XFCE desktop; VM `lunduke-os` at `192.168.122.77`, RDP `192.168.8.10:3390`), plus backwards compatibility to Devuan Chimaera (`glibc >= 2.31`, `SDL >= 2.0.14`).  
**License:** Apache License, Version 2.0 (`LICENSE`, 100% original code & NanoBanana 3 artwork).

---

## 1. C11 Engine, Wide Arithmetic & 3-Way Parity (`P3-A1`, `P3-A2`)

- **Language & Wide Arithmetic (`P3-A1`):**
  - Implement the complete `docs/ENGINE-CONTRACT.md` (`A1–A9` + `N1–N7`) in C11 with a guarded `__int128` compiler extension (`linux/src/b24_engine.{h,c}` + `linux/src/b24_parity_cli.c`).
  - Keep `__int128` strictly internal to `.c` implementation files (never exposed in `b24_engine.h`), guard with `#ifndef __SIZEOF_INT128__` + `_Static_assert(__SIZEOF_INT128__ == 16, ...)`, and compile **and link** real wide division/remainder under BOTH macOS `clang` AND `zig cc -target x86_64-linux-gnu.2.31 -std=c11 -Wall -Wextra -Werror`.
  - Enforce `N1` ordering (`syntax -> DIV_BY_ZERO -> raw |x| <= Int64.max`) on string decode, widen to `__int128` before arithmetic, normalize & reduce by 128-bit GCD, and range-check reduced arithmetic outputs.
  - Document memory ownership clearly for ASTs, analysis results, and CLI buffers; require fatal ASan/UBSan (`-fsanitize=address,undefined -fno-omit-frame-pointer`) AND explicit macOS `leaks --atExit` (`0` leaks / `0` bytes, verifying leak detection is active) across the full C parity run, repeated requests, and simulated partial-allocation failures.
- **Mandatory 3-Way Parity Gate (`P3-A2`):**
  - `make test-all` builds a host-native C parity CLI (`build/b24_parity_cli`, zero SDL or Zig prerequisite!) and runs `tests/check_parity.py` comparing raw UTF-8 JSON lines and exact response counts across **ALL THREE CLIs (`TypeScript`, `Swift 6`, AND `C11`)** on all **`196` baseline requests AND all `31` derived bot replays (`0` diffs)**, retaining the independent Python oracle and covering `A10` + `N1–N7` (including both directions of `N6` `"\u{212A}"` vs `"K"` UTF-8 byte comparison and `N7` negative-sum zero-term bag swap).
  - Preserve all prior Phase 0–2 gates untouched and green (`make build-web`, `make test-web`, `make test-server`, and `apple/Better24App/verify_apple_app.sh` verified after merge).

---

## 2. Reproducible NanoBanana 3 Deck Pipeline & Bounded Pure-C PNG Codec (`P3-A3`, `P3-A4`)

- **Cross-Platform Reproducible Deck Converter (`scripts/build_linux_decks.py`, `P3-A3`):**
  - Uses one pinned cross-platform pipeline (`python3 -B`, `from __future__ import annotations`, stdlib `zlib`+`struct` ONLY — zero Pillow / zero macOS-only `sips`): decodes the 8 `768×768` NanoBanana 3 `.jpg` files via `djpeg -rgb` (standard `libjpeg-turbo` on macOS & Debian/Devuan, with documented `ffmpeg` fallback), applies exact integer 2×2 box-filter downsampling (`768×768 -> 384×384`, `(p0+p1+p2+p3+2)>>2`), decodes `assets/icon/app-icon-1024.png` in pure Python `zlib` with exact integer 4×4 box-filter downsampling (`1024×1024 -> 256×256`), strips all metadata, and emits canonical deterministic zlib-level-9 non-interlaced RGBA8 PNGs with identical SHA-256 hashes across clean rebuilds on macOS and Linux.
  - Generates Linux `decks/manifest.json` referencing the packaged `.png` files, validates all 4 deck IDs (`linen-classic`, `midnight-deco`, `retro-90s`, `botanical-salon`) and relative paths, rejects missing assets at build time, and exercises missing-deck fallback to `linen-classic`.
  - Verifies **rendered** WCAG 2.2 AA contrast (`>= 4.5:1` numerals & red `6`/`9`, `>= 3.0:1` diamond pips, adding subtle opaque/translucent badge backing if ever needed) plus color-independent bottom underline on `6` and `9` and crisp suit symbols across all 4 decks.
  - Smoke captures MUST include **Botanical Salon** as well (`solo_linen_90s.png`, `solo_teal_retro_90s.png`, `solo_midnight_deco_90s.png`, `solo_botanical_90s.png`, `playing_cards_90s.png`, `buzzer_4p_90s.png`).
- **Bounded Pure-C11 PNG Codec (`linux/src/b24_png.{h,c}` + `tests/test_linux_png.c`, `P3-A4`):**
  - Accepts non-interlaced 8-bit RGBA (`bit_depth == 8`, `color_type == 6`, `compression == 0`, `filter == 0`, `interlace == 0`) plus stored-DEFLATE RGBA8 encoder for `--smoke-test` screenshots.
  - Hard numeric limits checked with overflow-safe arithmetic BEFORE allocation: dimensions `1..4096`, max pixels `<= 16,777,216`, max input bytes `<= 64 MiB`, max chunks `<= 4096`, exact inflated output `(w * 4 + 1) * h`.
  - Concatenates consecutive `IDAT` chunks as one zlib stream (including splits across the 2-byte zlib header and 4-byte Adler-32 trailer!), validates chunk order (`IHDR` first, `IDAT` contiguous, `IEND` last), per-chunk CRC-32, zlib framing + Adler-32, exact scanline length & filters `0..4`, bounded ancillary chunk skip (including `bKGD`), and rejects unknown critical chunks.
  - Tested under normal + ASan/UBSan (`make test-linux-png`): bidirectional pixel verification against Python `zlib` on all 8 NanoBanana 3 deck PNGs + `Better24.png`, malformed fixtures exercising every validation layer, AND a bounded sanitizer fuzz run (e.g., `10,000` mutated inputs seeded from the real deck PNGs)!

---

## 3. SDL 2.0.14 Dynamic Loader, 90's LCOS UI, Timer Regression Tests & Atomic XDG Persistence (`P3-A5`, `P3-A6`, `P3-A7`)

- **ABI-Pinned SDL 2.0.14 Dynamic Loader (`b24_sdl2_loader.{h,c}` + `tests/test_sdl2_abi.c`, `P3-A5`):**
  - Strictly SDL 2.0.14 ABI (uses `SDL_GetPerformanceCounter` / `SDL_GetPerformanceFrequency`, integer wheel deltas, `BS_SDL_PIXELFORMAT_RGBA32`, `BS_SDL_INIT_EVENTS = 0x00004000u`, `SDL_WasInit`).
  - Linux dynamic mode (`B24_SDL2_DYNAMIC=1`) loads `libSDL2-2.0.so.0` (`RTLD_NOW | RTLD_LOCAL`); macOS test mode loads Homebrew `libSDL2-2.0.0.dylib` (explicit override via `B24_SDL2_LIB` for test diagnostics). Tests missing-library, missing-symbol, and below-`2.0.14` version diagnostics explicitly!
  - True headless `--smoke-test <dir>`: runs with `SDL_VIDEODRIVER=x11` and `DISPLAY`/`WAYLAND_DISPLAY` unset; asserts via **`SDL_WasInit(VIDEO | AUDIO) == 0`** that video and audio remain uninitialized; renders via offscreen surface + `SDL_CreateSoftwareRenderer`; verifies all writes are strictly confined to `<dir>` (zero writes to XDG config!).
  - Strict teardown order on BOTH success and partial init failure: stop audio/callbacks -> `b24_retro_ui_set_renderer(NULL)` (destroy textures) -> `DestroyRenderer` -> `DestroyWindow`/`FreeSurface` -> `SDL_Quit` -> `dlclose`.
- **90's LCOS UI, Built-in 8×16 VGA Font & Timer State Machine (`b24_font8x16.h`, `b24_game_session.{h,c}`, `b24_retro_ui.{h,c}`, `P3-A6`):**
  - Authentic `#C0C0C0` beveled 3D chrome, `#000080` navy dialogs, recessed 4-pane status bar, built-in 8×16 VGA bitmap font + crisp integer-scaled card numerals, 4 NanoBanana 3 decks, 4 felt themes (default **`95 Desktop Teal #008080`**), Solo (`Classic 1–9`, `A–10`, `A–K` including *"No Solution"*), Timed Blitz (3m + Daily 10-Card Seed), vs. Non-LLM Bots (`Easy/Medium/Hard/Master`), 4-Player Local Buzzer (`Q/P/Z/M`), Type Expression modal (`Ctrl+E`), Statistics & Drift modal (`Ctrl+I`), and synthesized PCM audio with silent fallback.
  - **Promote ALL Phase 2 Timer Lessons into C11 Fake-Clock Unit Tests (`tests/test_linux_session.c`):**
    - Injectable monotonic clock (`uint64_t (*now_ms)(void *ctx)`).
    - Anchored absolute Blitz deadline across skips & redeals; expire at `now >= deadline` BEFORE processing gameplay input.
    - Bitmask of overlapping pause reasons (`PAUSE_MODAL | PAUSE_MENU | PAUSE_FOCUS_LOST | PAUSE_MODE_SWITCH`) so closing a menu while unfocused keeps timers paused!
    - Preserve remaining time across pause/resume through bot decision, claim, execution, and post-solve advance; invalidate stale work via `generation_id` on reset, new deal, rematch, and mode switch.
    - Mandatory fake-clock unit tests: 10 rapid skips (Blitz deadline unchanged, ends at exact 180,000ms), exact Blitz and 15,000ms buzzer deadline ties (`now == deadline`), nested overlapping pauses, and late bot callback after reset!
- **Atomic Versioned XDG Settings & Telemetry (`b24_storage.{h,c}`, `P3-A7`):**
  - Versioned (`schema_version=1`), bounded (`500`-record telemetry cap matching Phase 2) XDG INI store at `${XDG_CONFIG_HOME:-$HOME/.config}/better24/Better24.ini` (absolute `$XDG_CONFIG_HOME` only; relative rejected to fallback).
  - Validates A9 `SolveRecord`s on both load and save; serializes concurrent writers cleanly (advisory `flock` lock file or safe unique `O_CREAT|O_EXCL` temp naming + atomic `rename`); recovers cleanly from corrupt/old state.
  - Unit tests covering absolute vs relative XDG paths, malformed/old state recovery, 500-record retention overflow, concurrent saves, and injected write/fsync/rename failures (proving previous file survives pre-rename failure, and post-rename dir-fsync failure is reported explicitly as uncertain durability!).

---

## 4. ELF64 Audit, Reproducible Tarball & Chief-Only Live LCOS VM Gate (`P3-A8`, `P3-A9`)

- **Packaging & Binary Audit (`tests/check_linux_elf.py`, `Makefile`, `P3-A8`):**
  - `make linux`: cross-compiles `x86_64-linux-gnu.2.31` ELF64 (`B24_SDL2_DYNAMIC=1`, `-Wl,--strip-all`), packages `build/linux-dist/Better24/` and `build/Better24-linux-x86_64.tar.gz` (`Better24` `0755`, `Better24.desktop`, `Better24.png`, `README-LCOS.txt`, `LICENSE`, `decks/manifest.json`, 8 deck PNGs).
  - `make test-linux`: audits ELF64 `EM_X86_64`, `PT_INTERP=/lib64/ld-linux-x86-64.so.2`, `DT_NEEDED` allowlist (`libc.so.6`, `libm.so.6`, `libdl.so.2`, `libpthread.so.0`), parsed `DT_VERNEED <= GLIBC_2.31` (failing if absent), zero `RPATH`/`RUNPATH`, zero host paths; audits tarball exact member list, hashes, modes, `uid=0/gid=0/uname=''/gname=''`, fixed `mtime=1700000000`, `gzip mtime=0`, rejecting duplicates/traversal/absolute paths/symlinks/special entries, and verifies **identical SHA-256 across two consecutive clean tarball builds**!
  - `make linux-native`: builds direct-link binary (`B24_SDL2_DYNAMIC=0`) and verifies headless `--smoke-test` passes cleanly.
- **Chief-Only Live LCOS 1.0.2 VM Deployment Gate (`P3-A9` — Executed ONLY by Chief After Opus Acceptance & Merge to `main`):**
  - Hydrogen High and Opus 5.5 High work strictly locally on macOS (zero SSH to `192.168.8.10` or LCOS VM).
  - After Opus returns `VERDICT: ACCEPTED` and Chief merges to `main`, Chief records the merged commit SHA + `Better24-linux-x86_64.tar.gz` SHA-256, deploys as `lee` to `/home/lee/.local/opt/better24/` inside `lunduke-os` (`192.168.122.77`), installs `~/.local/share/applications/Better24.desktop` (`Exec=/home/lee/.local/opt/better24/Better24`, `Icon=better24`) and `~/.local/share/icons/hicolor/256x256/apps/better24.png`, runs live headless `./Better24 --smoke-test /tmp/b24_lcos_smoke` (retaining exit code, loaded SDL `2.32.4` version, and PNGs), launches Better24 live on the LCOS XFCE desktop, exercises gameplay & deck switch & XDG persistence across relaunch, and captures live display screenshot via `vmctl.py shot`!

---

## 5. Definition of Done (Phase 3)

- `make test-c-engine` (normal + ASan/UBSan + `leaks --atExit` `0` bytes), `make test-all` (3-way TS+Swift+C11 `196` baseline + `31` replay vectors, `0` diffs), `make test-linux-png` (normal + ASan/UBSan + 10k fuzz), `make test-linux-ui` (`test_sdl2_abi` + `test_linux_session` + `test_linux_storage` + `SDL_VIDEODRIVER=x11` headless normal & ASan smoke), `make linux && make test-linux`, and `make linux-native` all pass with exit `0` and `0` compiler warnings.
- Chief visual inspection of all 6 smoke renders (including Botanical Salon) + **Opus 5.5 High** independent review (`VERDICT: ACCEPTED`).
- Post-merge Chief live deployment & visual verification inside `lunduke-os` (`LCOS 1.0.2`, `192.168.8.10:3390`).
