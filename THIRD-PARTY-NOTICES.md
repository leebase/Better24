# Third-Party Notices & License Audit

## 1. Better24 Original Work — Apache License, Version 2.0

All source code, documentation, build scripts, test harnesses, and commissioned NanoBanana 3 card artwork (`assets/decks/**`, `assets/icon/**`) in this repository are **100% original works** licensed under the **[Apache License, Version 2.0](LICENSE)**.

Unlike projects that embed upstream GPL code, **Better24 contains zero GPL or LGPL source code** and **zero vendored third-party C, Swift, or font libraries**.

---

## 2. Runtime & Build Dependencies by Platform

### A. Mathematical Engines (`packages/engine`, `apple/Better24Engine`, `linux/src/b24_engine.*`)
- **Runtime dependencies:** **None** (zero external packages in TypeScript, Swift 6, and C11).
- **Build/dev tool:** TypeScript (`^7.0.2`, Apache-2.0) for compiling/typechecking `packages/engine`.

### B. Web PWA (`web/`) & Multiplayer Server (`server/`, `docker/`)
| Package / Component | Scope | License | Notes |
|---|---|---|---|
| [`ws`](https://github.com/websockets/ws) (`^8.23.2`) | Runtime (Docker/Server only) | MIT | Only production dependency inside the runtime Docker container |
| [`vite`](https://vite.dev/) (`^6.4.6`) | Build-time only (`web/`) | MIT | Bundles static PWA assets; not shipped at runtime |
| [`typescript`](https://www.typescriptlang.org/) (`^7.0.2`) | Build/test-time only | Apache-2.0 | Typechecking and server compilation |
| `@types/node`, `@types/ws` | Build/test-time only | MIT | TypeScript type definitions |
| `node:24-alpine` (Docker base image) | Container runtime | MIT (Node.js) / Alpine Linux packages | Standard official Node.js Alpine image; not committed to this repository |

### C. Native Apple Application (`apple/Better24App`)
- **Runtime dependencies:** Apple system frameworks only (`SwiftUI`, `Foundation`, `Observation`, `UniformTypeIdentifiers`, `UIKit`/`AppKit`).
- **Third-party Swift packages:** **None.**
- **Bundled fonts:** **None** (uses Apple system typography).

### D. Native LCOS / Devuan Linux Edition (`linux/`)
- **Vendored third-party libraries:** **None.** PNG decoding/encoding (`b24_png.c`), 8×16 bitmap font (`b24_font8x16.h`), exact-rational solver (`b24_engine.c`), and XDG INI persistence (`b24_storage.c`) are all original Apache-2.0 C11 code.
- **Dynamic system library loaded at runtime via `dlopen`:**
  - **SDL2 (`libSDL2-2.0.so.0`, `>= 2.0.14`)** — Licensed under the **zlib License** (https://www.libsdl.org/license.php). SDL2 is **not** vendored or statically linked; Better24 dynamically loads the user's OS-installed `libSDL2-2.0.so.0` at runtime.
  - Standard POSIX / GNU C runtime libraries (`libc.so.6`, `libm.so.6`, `libdl.so.2`, `libpthread.so.0`) supplied by the target OS.
- **Optional build-time tools (not shipped in binary):**
  - `zig` (MIT) for cross-compiling `x86_64-linux-gnu.2.31` from macOS, or `gcc`/`clang` for native Linux builds.
  - `djpeg` (`libjpeg-turbo`, BSD/IJG) + Python 3 stdlib (PSF) when regenerating `384×384` PNG decks from `assets/decks/*.jpg`.

---

## 3. Artwork & Trademark Disclaimers

- **Card Artwork (`assets/decks/**`, `assets/icon/**`):** Original deck borders, backs, palettes, and icon artwork commissioned specifically for Better24 using Google NanoBanana 3 and released under Apache-2.0. Visual layouts use original geometric diamond difficulty pips and distinct framing rather than reproducing commercial card trade dress.
- **24 Game Rules:** Better24 is an independent software implementation of classic 4-number arithmetic puzzles. It is **not** affiliated with, sponsored by, or endorsed by Suntex International Inc. or the commercial *24® Game*.
- **The Lunduke Computer Operating System (LCOS):** The Linux edition is an unofficial community release built to run cleanly on LCOS and Devuan Linux; it is **not** officially affiliated with or endorsed by The Lunduke Journal.
