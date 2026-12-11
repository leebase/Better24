Better24 — Native Lunduke Computer Operating System (LCOS) / Devuan Linux Edition
==================================================================================

Version: Phase 3 (Native C11 + SDL2 90's Edition)
License: Apache License, Version 2.0 (100% original code & NanoBanana 3 artwork)
Target ABI: x86_64 ELF64, glibc >= 2.31, dynamic SDL2 (>= 2.0.14 via libSDL2-2.0.so.0)

Features
--------
- 100% Offline: Zero network calls, zero telemetry upload, zero cloud dependencies.
- Exact Rational Engine: 128-bit exact rational arithmetic, exhaustive 4-card solver,
  3-tier tournament hints, and deterministic SplitMix64 seeded decks & bots.
- 4 Game Modes:
  1. Solo (Classic 1-9, Playing Cards A-10 & A-K, including "No Solution" claims)
  2. Timed Blitz (3:00 anchored countdown + Daily 10-Card Seed)
  3. vs Non-LLM Computer Opponents (Easy, Medium, Hard, Master)
  4. 4-Player Local Buzzer (Q / P / Z / M with 15s shot clock)
- 4 NanoBanana 3 Decks: Classic Linen, Midnight Art Deco, Retro 90's Desktop,
  and Botanical Salon, plus 4 tabletop felt themes (default: 95 Desktop Teal #008080).
- Accessibility: Red highlight PLUS bottom underline on 6 and 9, geometric diamond
  difficulty pips, and WCAG 2.2 AA contrast.

Installation (User-Local on LCOS / Devuan XFCE)
-----------------------------------------------
  mkdir -p ~/.local/opt/better24 ~/.local/share/applications ~/.local/share/icons/hicolor/256x256/apps
  tar -xzf Better24-linux-x86_64.tar.gz -C ~/.local/opt/better24 --strip-components=1
  cp ~/.local/opt/better24/Better24.desktop ~/.local/share/applications/Better24.desktop
  cp ~/.local/opt/better24/Better24.png ~/.local/share/icons/hicolor/256x256/apps/better24.png

Headless Verification
---------------------
  SDL_VIDEODRIVER=x11 DISPLAY= WAYLAND_DISPLAY= ~/.local/opt/better24/Better24 --smoke-test /tmp/b24_smoke

Settings & Local Telemetry
--------------------------
  Stored atomically in ${XDG_CONFIG_HOME:-$HOME/.config}/better24/Better24.ini
  (schema_version=1, bounded to 500 solve records, zero PII).
