# Better24 — Phase 3 Verification & Architecture Report (Native LCOS / Devuan 90's Linux C11 + SDL2 Edition)

**Branch:** `phase3/lcos-linux`  
**Implementation:** Gemini 4 Hydrogen High  
**Owner Scope (`P3-A9`):** `linux/**`, `scripts/build_linux_decks.py`, `tests/check_parity.py`, `tests/test_linux_png.c`, `tests/test_sdl2_abi.c`, `tests/test_linux_session.c`, `tests/test_linux_storage.c`, `tests/check_linux_elf.py`, `Makefile`, `docs/PHASE3-REPORT.md` (zero edits to `assets/`, `apple/Better24App/`, `web/`, `server/`, `docker/`, or `packages/`).

---

## 1. Architecture & Amendment Compliance (`P3-A1..P3-A9`)

### `P3-A1` & `P3-A2`: Pure C11 Mathematical Engine & 3-Way Parity
- **`linux/src/b24_engine.{h,c}` + `linux/src/b24_parity_cli.c`:**
  - Compiled cleanly under `-std=c11 -Wall -Wextra -Werror` (`0` warnings) on both host `cc` (Apple clang) and `zig cc -target x86_64-linux-gnu.2.31`.
  - `__int128` is strictly internal to `b24_engine.c` (`#ifndef __SIZEOF_INT128__` + `_Static_assert(__SIZEOF_INT128__ == 16, ...)`) and never exposed in `b24_engine.h`.
  - Implements 100% of `docs/ENGINE-CONTRACT.md` (`A1–A9` + `N1–N7`), including `N1` (`syntax -> DIV_BY_ZERO -> raw |x| <= Int64.max -> GCD reduction`), `N2` unsigned ASCII seed grammar, `N3` `1 <= nextBelow <= UINT64_MAX`, `N4` `solveMs <= 2^53 - 1`, `N6` raw unsigned UTF-8 byte comparator (`"\u{212A}"` vs `"K"` tested both orders), and `N7` negative additive full-bag swap with zero term.
  - **`make test-c-engine`:** Normal + ASan/UBSan (`-fsanitize=address,undefined -fno-omit-frame-pointer`) + Zig `x86_64-linux-gnu.2.31` compile + macOS `MallocStackLogging=1 leaks --atExit` verified **`0 leaks for 0 total leaked bytes`** on `--self-test` (including repeated requests, partial-allocation failure injection, `100,000` nested `[` JSON depth bound, `60,000`-term `canonical_ast` length bound, and `> 64`-deep expression nesting bound) AND on the full `208`-vector parity manifest, plus ASan CLI stdin regression checks for deep JSON and oversized `canonical_ast`.
  - **`make test-all`:** Builds host-native `build/b24_parity_cli` (zero SDL/Zig prerequisite) and runs `tests/check_parity.py` comparing raw UTF-8 JSON lines across **TypeScript, Swift 6, and C11** on **`208` baseline vectors** (`495` Classic hands, `404` solvable, `91` unsolvable, `1,297` canonical solutions, `90` A–10 hands, `117` A–K hands, plus embedded-NUL `\u0000` rejection vectors for `cmd`, `seed`, `rational`, `op`, `handKey`, `deckType`, `skill`, and `verify_expr`) AND **`31` derived bot replays**: **`0` diffs**.

### `P3-A3` & `P3-A4`: Deterministic NanoBanana 3 Deck Pipeline & Bounded C11 PNG Codec
- **`scripts/build_linux_decks.py`:** Pure Python 3 stdlib (`zlib` + `struct`, zero Pillow / zero `sips`). Decodes the 8 `768×768` NanoBanana 3 `.jpg` assets via `djpeg -rgb` (with `ffmpeg` fallback), applies exact integer 2×2 box-filter downsampling (`384×384`), decodes `assets/icon/app-icon-1024.png` in pure Python `zlib` with exact 4×4 box-filter downsampling (`256×256`), strips metadata, verifies WCAG 2.2 AA contrast, and emits deterministic RGBA8 PNGs + Linux `decks/manifest.json`.
- **`linux/src/b24_png.{h,c}` + `tests/test_linux_png.c` (`make test-linux-png`):**
  - Enforces hard caps (`1..4096` dims, `<= 16,777,216` pixels, `<= 64 MiB` input, `<= 4096` chunks, overflow-safe `(w * 4 + 1) * h`) before allocation.
  - Decodes non-interlaced 8-bit RGBA (`filters 0..4`), concatenates contiguous `IDAT` chunks (including splits across the 2-byte zlib header and 4-byte Adler-32 trailer), validates table-accelerated CRC-32, zlib framing, strict Huffman tree completeness (rejecting incomplete literal/length trees such as `{sym0: 1, sym256: 2}` and oversubscribed trees while allowing RFC 1951 single-symbol length-1 distance/code-length trees), Adler-32, bounded ancillary skip (`bKGD`, `tEXt`), rejects unknown critical chunks, and includes a stored-DEFLATE RGBA8 encoder.
  - Verified under normal + ASan/UBSan with bidirectional Python `zlib` pixel checks on all 9 PNG assets + C encoder, direct fixed-Huffman (`btype == 1`) decoding, incomplete/oversubscribed Huffman rejection tests, malformed fixtures, and a **10,000-input seeded ASan/UBSan fuzz run** (including `5,000` CRC-valid `IDAT` mutations reaching the DEFLATE inflater and scanline unfilter paths).

### `P3-A5`, `P3-A6`, `P3-A7`: SDL 2.0.14 Loader, 90's LCOS UI, Session Timers & Atomic XDG Persistence
- **`linux/src/b24_sdl2_loader.{h,c}` + `tests/test_sdl2_abi.c`:** ABI-pinned SDL 2.0.14 loader (`_Static_assert` + `offsetof` parity against `<SDL2/SDL.h>`), `dlopen("libSDL2-2.0.so.0", RTLD_NOW | RTLD_LOCAL)` in `B24_SDL2_DYNAMIC=1`, direct link in `B24_SDL2_DYNAMIC=0` (`make linux-native`), explicit missing-library / missing-symbol / `< 2.0.14` version diagnostics, and synthetic event round-trip.
- **True Headless `--smoke-test <dir>`:** Runs under `env -u DISPLAY -u WAYLAND_DISPLAY SDL_VIDEODRIVER=x11` initializing ONLY `BS_SDL_INIT_EVENTS` (`0x00004000u`), asserting `SDL_WasInit(VIDEO | AUDIO) == 0`, rendering via offscreen surface + `SDL_CreateSoftwareRenderer`, confining all writes to `<dir>` (`xdg_writes=0`, `audio=0`), and verifying strict teardown order on both success and simulated partial-init failure.
- **90's LCOS UI (`b24_font8x16.h`, `b24_retro_ui.{h,c}`, `b24_linux_main.c`):** `#C0C0C0` 3D beveled chrome, `#000080` navy dialogs, recessed 4-pane status bar, built-in 8×16 VGA bitmap font + rotated integer-scaled numerals (`0°/90°/180°/270°`), red highlight **plus** bottom underline on `6` and `9`, diamond difficulty pips, 4 NanoBanana 3 decks (with missing-deck fallback to `linen-classic`), 4 felt themes (default `95 Desktop Teal #008080`), Solo (`Classic 1–9`, `A–10`, `A–K`, *"No Solution"*), Timed Blitz (3m + Daily 10-Card Seed), vs. Non-LLM Bots (`Easy/Medium/Hard/Master`), 4-Player Local Buzzer (`Q/P/Z/M`), Type Expression (`Ctrl+E`), New Seeded Deal (`Ctrl+N`), Statistics & Empirical Drift (`Ctrl+I`), About, Notice, and PCM audio synth with silent fallback.
- **Fake-Clock Session Tests (`tests/test_linux_session.c`):** Verifies anchored 180s Blitz deadline across 10 rapid skips, exact `now == deadline` ties for Blitz and 15s buzzer, all-forfeited buzzer completion via wrong *"No Solution"*, overlapping pause-reason bitmask (`MODAL | MENU | FOCUS_LOST | MODE_SWITCH`), bot pause/resume across claim/execution/post-solve advance, `generation_id` increments on every card load and `reset_hand` (rejecting stale async bot callbacks across skip and reset), and zero telemetry on unsolvable 52-card hands.
- **Atomic XDG Persistence (`b24_storage.{h,c}` + `tests/test_linux_storage.c`):** Versioned (`schema_version=1`), bounded (`500`-record cap) INI store at `${XDG_CONFIG_HOME:-$HOME/.config}/better24/Better24.ini` (`0700` dir, `O_CREAT|O_EXCL|O_WRONLY` `0600` temp, `EINTR`/short-write loop, `fsync(fd)` + `close(fd)`, `rename`, dir `fsync`, advisory `flock` lock file). Tested for absolute vs relative XDG paths, corrupt/old-schema recovery, 500-record overflow, 4-writer concurrency, pre-rename failure preservation, and explicit post-rename `DIR_FSYNC` `DURABILITY_UNCERTAIN` reporting.

---

## 2. Observed Verification Results (`make` Gates)

| Gate | Scope & Assertions | Result |
|---|---|---|
| `make test-c-engine` | Normal + ASan/UBSan + Zig `x86_64-linux-gnu.2.31` compile + `leaks --atExit` (`--self-test` & 208-vector parity + ASan DoS bounds) | **PASS** (`0` warnings, `0 leaks for 0 total leaked bytes`) |
| `make test-all` | TS (`10/10`) + Swift 6 (`7/7`) + 3-way `check_parity.py` (`208` baseline incl. `\u0000` vectors + `31` bot replays) | **PASS** (`0` diffs across TS, Swift 6, C11) |
| `make test-linux-png` | Normal + ASan/UBSan (`filters 0..4`, fixed+dynamic Huffman, malformed/incomplete-Huffman fixtures, `10,000` CRC-aware fuzz inputs) + Python `zlib` parity on 9 assets + C encoder | **PASS** |
| `make test-linux-ui` | `test_sdl2_abi` (`SDL 2.32.10` dlopen) + `test_linux_session` (normal & ASan) + `test_linux_storage` (normal & ASan) + headless `x11` smoke (`normal` & ASan) | **PASS** (`video=0, audio=0, xdg_writes=0`) |
| `make linux && make test-linux` | `zig cc` `x86_64-linux-gnu.2.31` stripped ELF64 + `check_linux_elf.py` + 2-build tarball SHA-256 identity | **PASS** (see details below) |
| `make linux-native` | Direct-link (`B24_SDL2_DYNAMIC=0`) `-Wall -Wextra -Werror` + headless `x11` smoke | **PASS** (`0` warnings, `video=0, audio=0, xdg_writes=0`) |

### ELF64 Audit & Reproducible Tarball (`build/Better24-linux-x86_64.tar.gz`)
- **Tarball SHA-256 (identical across consecutive clean builds):**  
  `4045872976236c4ae34e50f9a3d52683907aa6f80aa82eb9c5bfab5ead03f8b1`
- **ELF64 Binary (`Better24/Better24`):**
  - `e_machine`: `EM_X86_64`
  - `PT_INTERP`: `/lib64/ld-linux-x86-64.so.2`
  - `DT_NEEDED`: `libm.so.6`, `libpthread.so.0`, `libc.so.6`, `libdl.so.2`
  - `DT_VERNEED`: `GLIBC_2.2.5`, `GLIBC_2.7`, `GLIBC_2.29` (max `2.29 <= 2.31`)
  - `RPATH` / `RUNPATH`: none; host paths (`/Users/`, `/opt/homebrew/`): none
- **Tarball Contents (`14` files, `uid=0`, `gid=0`, `mtime=1700000000`, `gzip mtime=0`):**
  - `Better24/Better24` (`0755`): `206409635f40b119e909c96a891ad50f587d814636e674fb8aafa076c22f0769`
  - `Better24/Better24.desktop` (`0644`): `44f0447c042507b0579cb1262d7ef49135dd711ac552a4fd304a5f9ea5963fd6`
  - `Better24/Better24.png` (`0644`): `62b2845ab635a226f6d68db385e8cd6bed1623dc66805420d4f2c03747a0e378`
  - `Better24/LICENSE` (`0644`): `73c83c60d817e7df1943cb3f0af81e4939a8352c9a96c2fd00451b1116fa635c`
  - `Better24/README-LCOS.txt` (`0644`): `5fe375fc5c439141630eef8c8b3664bc57b4fb15359ded9a750d1f7e54cbcb48`
  - `Better24/decks/manifest.json` (`0644`): `a423d41fccb622a3cda39b39d0afc420fab0510cf0cba48b8b11b3c9edc6933e`
  - 8 NanoBanana 3 PNGs (`Better24/decks/{linen-classic,midnight-deco,retro-90s,botanical-salon}/{face,back}.png`, `0644`)

### Headless Smoke Screenshots (`build/smoke-linux/`)
- `build/smoke-linux/solo_linen_90s.png`
- `build/smoke-linux/solo_teal_retro_90s.png`
- `build/smoke-linux/solo_midnight_deco_90s.png`
- `build/smoke-linux/solo_botanical_90s.png`
- `build/smoke-linux/playing_cards_90s.png`
- `build/smoke-linux/buzzer_4p_90s.png`

---

## 3. Pending Chief-Only Live LCOS 1.0.2 VM Deployment Checklist (`P3-A9`)

> Per `P3-A9`, Hydrogen High worked strictly locally on macOS (`0` SSH / VM touches). Execute the following checklist on `lunduke-os` (`192.168.122.77`, RDP `192.168.8.10:3390`) after Opus acceptance and merge to `main`:

- [ ] Verify merged commit SHA and confirm `sha256sum Better24-linux-x86_64.tar.gz` equals `4045872976236c4ae34e50f9a3d52683907aa6f80aa82eb9c5bfab5ead03f8b1`.
- [ ] Deploy as `lee` to `/home/lee/.local/opt/better24/`:
  ```bash
  mkdir -p ~/.local/opt/better24 ~/.local/share/applications ~/.local/share/icons/hicolor/256x256/apps
  tar -xzf Better24-linux-x86_64.tar.gz -C ~/.local/opt/better24 --strip-components=1
  cp ~/.local/opt/better24/Better24.desktop ~/.local/share/applications/Better24.desktop
  cp ~/.local/opt/better24/Better24.png ~/.local/share/icons/hicolor/256x256/apps/better24.png
  ```
- [ ] Run live headless smoke inside LCOS:
  ```bash
  env -u DISPLAY -u WAYLAND_DISPLAY SDL_VIDEODRIVER=x11 /home/lee/.local/opt/better24/Better24 --smoke-test /tmp/b24_lcos_smoke
  ```
  Verify exit `0`, loaded SDL `2.32.4`, `video=0, audio=0, xdg_writes=0`, and inspect `/tmp/b24_lcos_smoke/*.png`.
- [ ] Launch `/home/lee/.local/opt/better24/Better24` live on the LCOS XFCE desktop (or via Application Menu -> Games -> Better24).
- [ ] Exercise tile merging, `Ctrl+E` Type Expression, deck switching (`Midnight Art Deco`, `Botanical Salon`), and verify `~/.config/better24/Better24.ini` persists across relaunch.
- [ ] Capture live LCOS display screenshot via `vmctl.py shot`.

---

## 4. Remediation Round 1 (R1) Summary

- **B1 (Embedded NUL rejection in parity CLI):** Added `jstr_ok` (`memchr(..., '\0', len) == NULL`) and length-checked object member lookup (`key_len`) across `linux/src/b24_parity_cli.c`; added 12 embedded-NUL regression vectors in `tests/check_parity.py` (`0` diffs across TS, Swift 6, C11).
- **B2 (Bounded JSON depth & `canonical_ast` length/recursion):** Added `MAX_JSON_DEPTH = 256` to `jparse_value` (returning `INVALID_ARGUMENT` cleanly on invalid/too-deep JSON lines), `128`-byte input cap and `B24_MAX_EXPR_DEPTH = 64` recursion cap in `linux/src/b24_engine.c`, plus `--self-test` and ASan CLI stdin regression checks for `100,000` nested `[` and `60,000`-term `"1+1+..."`.
- **B3 (`generation_id` bump on card load & `reset_hand`):** Incremented `s->generation_id++` in both `load_current_card_state` and `b24_session_reset_hand` (`linux/src/b24_game_session.c`) with fake-clock regression tests in `tests/test_linux_session.c`.
- **B4 (Strict Huffman completeness):** Enforced `left == 0` in `huff_build` (`linux/src/b24_png.c`, allowing single length-1 symbol only for distance/code-length tables), plus explicit incomplete (`{sym0: 1, sym256: 2}`), oversubscribed, and direct fixed-Huffman (`btype == 1`) tests in `tests/test_linux_png.c`.
- **Polish:** Added `5,000` CRC-valid `IDAT` fuzz iterations in `tests/test_linux_png.c` (with table-accelerated CRC-32 and fast-path bit refill in `huff_decode`), shared `lockout_buzzer_seat` helper so all-forfeited wrong *"No Solution"* advances cleanly in `linux/src/b24_game_session.c`, aligned `act_btn_rect` (`w = 60, gap = 5`) strictly inside the right panel's inner border in `linux/src/b24_retro_ui.c`, and guarded `hint.message` / `hint.expr` / `b24_get_hint` errors in `linux/src/b24_parity_cli.c`.

