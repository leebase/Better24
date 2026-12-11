# Better24 User Guide

Welcome to **Better24** — a fast, distraction-free implementation of the classic mental-math 24 card game for **Web / Self-Hosted Docker**, **iPhone / iPad / Apple Silicon Mac**, and **The Lunduke Computer Operating System (Devuan Linux)**.

---

## 1. How to Play 24

### Core Rules
1. **Use all four numbers once and only once.** You cannot skip a number or reuse one.
2. **Allowed operations:** Addition (`+`), subtraction (`−`), multiplication (`×`), and division (`÷`). No exponents, square roots, factorials, or digit concatenation (combining `2` and `4` into `24` is not allowed).
3. **Exact arithmetic applies:** Parentheses / grouping in any order are allowed, and **intermediate fractions and negative numbers are valid** as long as the final result equals exactly **`24`** — for example:
   $$8 \div \left(3 - \frac{8}{3}\right) = 8 \div \frac{1}{3} = 24$$
4. **Orienting `6` and `9`:** Because square cards are viewed from all four sides of a table, `6` and `9` are rendered in a high-contrast **red accent** *plus* a **color-independent baseline underline** so orientation is unmistakable for every player, including color-vision-deficient players.

### Difficulty Diamonds
Every solvable card displays **1, 2, or 3 geometric diamond pips** in the center medallion (computed directly by Better24's exact mathematical solver):
- **1 Diamond (Easy):** Direct arithmetic — solvable using simple addition/multiplication patterns or straightforward factors (e.g. `6 × 4`, `8 × 3`).
- **2 Diamonds (Medium):** Multi-step combinations often requiring grouping or subtraction/division structures.
- **3 Diamonds (Hard):** Rare or subtle solutions — frequently requiring unavoidable intermediate fractions or negative intermediates, or having very few distinct solutions.
- **Unsolvable Cards (Optional Decks):** In Playing Cards (`A–K`) or when *Guaranteed Solvable* is turned off, some deals have **no valid solution**. Click **No Solution** (`N`) to claim an unsolvable hand!

### Two Ways to Solve Any Card
1. **Progressive Tile Merging (Default):**
   - Click/tap (or press `1`–`4`) to select your first tile.
   - Click/tap (or press `+`, `-`, `*`, `/`) to pick an operation.
   - Click/tap a second tile to merge them into a single derived tile showing its exact rational value (such as `8/3` or `1/3`) and formula.
   - Repeat until one tile equals **`24`**! Made a wrong turn? Hit **Undo** (`Z`) or **Reset** (`R`).
2. **Direct Expression Entry:**
   - Click **Expr** / **Type^E** (or press `Ctrl+E` on Linux/Web, `⌘E` on Mac) and type a full mathematical equation like `(8 - 1) * 3 + 3` or `8 / (3 - 8 / 3)`, then press **Enter**.

---

## 2. Game Modes

| Mode | Where Available | How It Works |
|---|---|---|
| **Solo Deck Run** | Web, Apple, LCOS | Play through a deterministic seeded deck (`Classic 1–9`, `Playing Cards A–10`, `Playing Cards A–K`, or `Double Digits` on Web/Apple) with optional difficulty filter (`All`, `1-Dot`, `2-Dot`, `3-Dot`) and 3-tier tournament hints. |
| **Timed Blitz (3:00) & Daily 10-Card** | Web, Apple, LCOS | Race an anchored 3-minute countdown (pauses cleanly when modals/menus open, never drifts on skips) or play the deterministic 10-card daily seed. |
| **vs. Non-LLM Computer Bots** | Web, Apple, LCOS | Play head-to-head against deterministic algorithmic opponents (`Easy`, `Medium`, `Hard`, `Master` — zero AI inference costs). Bots simulate human think times and step-by-step tile merges using the exact solver. |
| **Same-Device 4-Player Tabletop / Buzzer** | Web, iPad (4-Sided Rotated), LCOS (`Q/P/Z/M`) | Family & tournament play on one device! First player to claim/buzz in gets a 15-second shot clock to solve. Wrong answer or timeout locks that seat out while remaining players can steal. |
| **Real-Time "With Friends" Multiplayer** | Web PWA + Docker | Create a private 6-character room with an invite secret and play live across phones, tablets, and desktops in either **Tournament Claim-and-Lock** or **Simultaneous Race** mode. |

### 3-Tier Tournament Hints
Available in Solo (and non-competitive practice) without spoiling the entire puzzle immediately:
- **Hint 1 (Final Operation):** Reveals the final operation of the simplest solution (e.g., *"Final step uses division (÷)"*).
- **Hint 2 (Last Step Preview):** Reveals the final equation step (e.g., *"Try reaching 8 and 1/3 to combine with ÷"*).
- **Hint 3 (Full Solution):** Displays the complete canonical expression.

---

## 3. Card Decks, Felt Themes & Accessibility

Better24 ships with **4 original NanoBanana 3 card decks**, selectable anytime without restarting your hand:
1. **Classic Linen (`linen-classic`)** — Warm cream linen paper with delicate gold filigree borders.
2. **Midnight Art Deco (`midnight-deco`)** — Deep obsidian & gold Art Deco geometric framing.
3. **Retro 90's Desktop (`retro-90s`)** — Beveled silver 1990s desktop chrome with teal corner jewels (pairs natively with LCOS / Devuan!).
4. **Botanical Salon (`botanical-salon`)** — Sage parchment with botanical corner medallions.

On Linux (LCOS), you can also choose from **4 tabletop felt themes**:
- **95 Teal (`#008080`)** *(default)*
- **Baize Green (`#0E5A36`)**
- **Midnight Navy (`#121A34`)**
- **Classic Slate (`#2F3B47`)**

Every deck is verified to meet **WCAG 2.2 AA** contrast (`>= 4.5:1` for primary and red `6`/`9` numerals, `>= 3.0:1` for diamond pips), and uses distinct geometric diamonds plus bottom underlines on `6`/`9` so color is never the sole indicator.

---

## 4. Installation & Platform Guides

### The Lunduke Computer Operating System / Devuan Linux (`x86_64`)

#### Option A: Portable Release Tarball (No Compiler Required)
Requires only standard `libsdl2-2.0-0` (pre-installed on LCOS 1.0.2):
```bash
sudo apt install libsdl2-2.0-0
mkdir -p ~/.local/opt/better24 ~/.local/share/applications ~/.local/share/icons/hicolor/256x256/apps
tar -xzf Better24-linux-x86_64.tar.gz --strip-components=1 -C ~/.local/opt/better24
cp ~/.local/opt/better24/Better24.png ~/.local/share/icons/hicolor/256x256/apps/better24.png
sed "s|^Exec=.*|Exec=$HOME/.local/opt/better24/Better24|; s|^Icon=.*|Icon=$HOME/.local/opt/better24/Better24.png|" \
  ~/.local/opt/better24/Better24.desktop > ~/.local/share/applications/Better24.desktop
update-desktop-database ~/.local/share/applications 2>/dev/null || true
```
Launch from **Applications → Games → Better24** or run `~/.local/opt/better24/Better24`.

#### Option B: Build Natively Directly on LCOS / Devuan
```bash
sudo apt install build-essential libsdl2-dev
git clone https://github.com/leebase/Better24.git
cd Better24
make linux-native
./build/Better24-native
```

#### LCOS Keyboard Shortcuts
| Key | Action |
|---|---|
| `1` – `4` | Select tile 1–4 |
| `+`, `-`, `*`, `/` | Select operator (`=` also acts as `+`) |
| `Z` or `Backspace` | Undo last tile merge |
| `R` | Reset current hand |
| `H` | Reveal next hint tier (1 → 2 → 3) |
| `N` | Claim *No Solution* |
| `S` | Skip current hand |
| `Enter` or `Space` | **Next Card** (after solving or claiming No Solution) |
| `Ctrl+E` | Open **Type Mathematical Expression** dialog (`Type^E`) |
| `Ctrl+N` | Open **New Seeded Deal** dialog |
| `Ctrl+I` | Open **Statistics & Empirical Drift** dialog |
| `Ctrl+Q` | Quit cleanly (saves settings & stats atomically) |
| `Q` / `P` / `Z` / `M` | 4-Player Local Buzzer claim keys (P1 / P2 / P3 / P4) |

#### Where LCOS Settings & Stats Are Stored
- `${XDG_CONFIG_HOME:-$HOME/.config}/better24/Better24.ini` (`schema_version=1`, atomic write-temp-fsync-rename, up to 500 local solve records, zero PII, zero network).

---

### Web PWA & Self-Hosted Docker

#### Local Loopback (Default Secure Mode)
```bash
git clone https://github.com/leebase/Better24.git
cd Better24
docker compose -f docker/docker-compose.yml up -d --build
```
Open `http://127.0.0.1:8024` in any desktop or mobile browser. You can install Better24 to your smartphone home screen as a Progressive Web App (PWA) for offline solo play.

#### Self-Hosting on a Home LAN
Create a `docker-compose.override.yml` (or pass environment variables) setting your host address and allowed origins:
```yaml
services:
  better24:
    ports:
      - "8024:8024"
    environment:
      ALLOWED_HOSTS: "127.0.0.1:8024,localhost:8024,your-lan-host:8024"
      ALLOWED_ORIGINS: "http://127.0.0.1:8024,http://localhost:8024,http://your-lan-host:8024"
```
Verify service health anytime at `GET /healthz`.

#### Playing "With Friends"
1. Tap **Friends** → **Create Room**.
2. Choose **Tournament (Claim-and-Lock)** or **Simultaneous Race**, deck type, and difficulty filter.
3. Share the **6-character room code** and **invite secret** with friends.
4. Players join on phones, tablets, or desktops — every move is validated authoritatively server-side.

---

### Apple (`iPhone`, `iPad`, Apple Silicon `Mac`)
The Apple application (`apple/Better24App`) is **100% offline** with zero network entitlements and zero tracking:
- **iPhone:** Portrait-optimized single-hand tile merging with haptic feedback and VoiceOver accessibility.
- **iPad:** Dedicated landscape & portrait workspaces plus **4-Sided Tabletop Multiplayer** — lay an iPad flat on a table so up to 4 players sit on opposite sides with outward-facing claim pods and a centered card stage.
- **Apple Silicon Mac:** Runs natively (`macOS arm64`) with full menu bar and keyboard shortcuts (`1`–`4`, `+`/`-`/`*`/`/`, `⌘Z` Undo, `⌘R` Reset, `⌘⇧H` Hint, `⌘E` Type Expression, `⌘N` New Deal, `⌘,` Settings).

---

## 5. Troubleshooting (Linux / LCOS)

- **`Failed to load libSDL2-2.0.so.0`:** Install SDL2 runtime (`sudo apt install libsdl2-2.0-0`). Better24 dynamically loads SDL2 at runtime so it never breaks across distro versions.
- **Mesa `failed to load driver: virtio_gpu` on xrdp:** Benign Mesa informational notice when running inside a remote RDP session; Better24 automatically uses SDL2's software renderer with crisp pixel-exact output.
- **Resetting local preferences:** Delete `~/.config/better24/Better24.ini` while Better24 is closed; it will recreate clean defaults on next launch.
