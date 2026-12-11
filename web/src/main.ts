import {
  type BotDecision,
  type BotSkillLevel,
  type ClassicDealtHand,
  type ClassicDifficultyFilter,
  type DeckType,
  EngineError,
  type HintResult,
  type Op,
  type PlayingCardDealtHand,
  type ReducerState,
  applyStep,
  createReducerState,
  dealClassicDeck,
  dealPlayingCardDeck,
  formatRationalDisplay,
  getHint,
  resetReducerState,
  simulateBotDecision,
  summarizeTelemetry,
  undoStep,
  verifyExpression,
} from "../../packages/engine/src/index.ts";
import "./styles.css";
import { renderClassicSquareCard, renderPlayingCardsRow } from "./cards.ts";
import {
  type DeckManifest,
  type DeckTheme,
  applyDeckCssVars,
  resolveDeckTheme,
} from "./decks.ts";
import { clear, el, installDialogLightDismissFallback } from "./dom.ts";
import {
  type SurfaceTheme,
  appendTelemetryRecord,
  clearTelemetryRecords,
  loadDailyProgress,
  loadSavedDeckId,
  loadSavedNickname,
  loadSurfaceTheme,
  loadTelemetryRecords,
  saveDailyProgress,
  saveDeckId,
  saveNickname,
  saveSurfaceTheme,
} from "./storage.ts";
import {
  FriendsWsClient,
  type RoomMode,
  type RoomSnapshot,
  parseJoinHash,
} from "./ws-client.ts";

type PlayMode = "solo" | "blitz" | "bots" | "tabletop" | "friends";
type DealtHand = ClassicDealtHand | PlayingCardDealtHand;

interface AppBanner {
  readonly kind: "info" | "success" | "error" | "hint";
  readonly text: string;
}

function isClassicDealt(h: DealtHand): h is ClassicDealtHand {
  return "slots" in h;
}

function randomU64String(): string {
  const arr = new Uint32Array(2);
  crypto.getRandomValues(arr);
  const val = (BigInt(arr[0]!) << 32n) | BigInt(arr[1]!);
  return val.toString();
}

function utcTodayKey(): string {
  const d = new Date();
  const y = d.getUTCFullYear();
  const m = String(d.getUTCMonth() + 1).padStart(2, "0");
  const day = String(d.getUTCDate()).padStart(2, "0");
  return `${y}-${m}-${day}`;
}

function dailySeedForDate(dateKey: string): string {
  return dateKey.replaceAll("-", "");
}

function opSymbol(op: Op): string {
  switch (op) {
    case "add":
      return "+";
    case "sub":
      return "−";
    case "mul":
      return "×";
    case "div":
      return "÷";
  }
}

class Better24App {
  private readonly root: HTMLElement;
  private manifest!: DeckManifest;
  private activeDeck!: DeckTheme;
  private surfaceTheme: SurfaceTheme = loadSurfaceTheme();
  private mode: PlayMode = "solo";

  // Live regions
  private politeLive!: HTMLElement;
  private mainStage!: HTMLElement;
  private headerSubtitle!: HTMLElement;
  private surfaceBtn!: HTMLButtonElement;
  private settingsDialog!: HTMLDialogElement;
  private statsDialog!: HTMLDialogElement;
  private rulesDialog!: HTMLDialogElement;

  // Shared local reducer workbench state
  private deckType: DeckType = "classic_1_9";
  private difficultyFilter: ClassicDifficultyFilter = "all";
  private guaranteedSolvable = true;
  private dealtHands: readonly DealtHand[] = [];
  private handIdx = 0;
  private reducer: ReducerState | null = null;
  private selectedTileId: number | null = null;
  private selectedOp: Op | null = null;
  private handStartedAt = performance.now();
  private maxHintTierRevealed: 0 | 1 | 2 | 3 = 0;
  private activeHint: HintResult | null = null;
  private banner: AppBanner | null = null;
  private showExprInput = false;

  // Solo score
  private soloSolved = 0;
  private soloAttempts = 0;

  // Blitz state
  private blitzVariant: "sprint3m" | "daily10" = "sprint3m";
  private blitzRunning = false;
  private blitzScore = 0;
  private blitzEndsAt = 0;
  private blitzTimerId: number | null = null;
  private blitzStartTime = 0;

  // Bot race state
  private botSkill: BotSkillLevel = "medium";
  private botRound = 0;
  private botHumanScore = 0;
  private botCpuScore = 0;
  private botDecision: BotDecision | null = null;
  private botStatusText = "";
  private botClaimTimerId: number | null = null;
  private botSolveTimerId: number | null = null;

  // 4-Corner Tabletop state
  private tabletopPlayerCount: 2 | 3 | 4 = 4;
  private tabletopScores = [0, 0, 0, 0];
  private tabletopLockedOut = new Set<number>();
  private tabletopActivePlayer: number | null = null;
  private tabletopShotClockEndsAt = 0;
  private tabletopTimerId: number | null = null;

  // Friends WebSocket multiplayer state
  private wsClient!: FriendsWsClient;
  private wsStatus: "disconnected" | "connecting" | "connected" = "disconnected";
  private wsSnapshot: RoomSnapshot | null = null;
  private wsNickname = loadSavedNickname() || "Player";
  private wsCreateDeck: DeckType = "classic_1_9";
  private wsCreateMode: RoomMode = "claim_lock";
  private wsCreateTarget = 5;
  private wsCreateGuaranteed = true;
  private wsJoinCode = "";
  private wsJoinSecret = "";
  private wsSelectedTileId: number | null = null;
  private wsSelectedOp: Op | null = null;
  private wsTickerId: number | null = null;

  constructor(root: HTMLElement) {
    this.root = root;
  }

  async init(): Promise<void> {
    const resp = await fetch("/assets/decks/manifest.json");
    if (!resp.ok) {
      throw new Error(`Failed to load deck manifest (${resp.status})`);
    }
    this.manifest = (await resp.json()) as DeckManifest;
    this.activeDeck = resolveDeckTheme(this.manifest, loadSavedDeckId());
    this.applyTheme();

    const hashJoin = parseJoinHash(window.location.hash);
    if (hashJoin) {
      this.wsJoinCode = hashJoin.roomCode;
      this.wsJoinSecret = hashJoin.inviteSecret;
      this.mode = "friends";
      try {
        history.replaceState(null, "", window.location.pathname + window.location.search);
      } catch {
        // Ignore history restrictions.
      }
    }

    this.wsClient = new FriendsWsClient({
      onStatusChange: (st) => {
        this.wsStatus = st;
        if (this.mode === "friends") this.renderStage();
      },
      onWelcome: (w) => {
        this.setBanner("success", `Joined room ${w.roomCode} as ${this.wsNickname}`);
      },
      onSnapshot: (snap) => {
        const prevRound = this.wsSnapshot?.roundId;
        this.wsSnapshot = snap;
        if (prevRound !== snap.roundId) {
          this.wsSelectedTileId = null;
          this.wsSelectedOp = null;
        }
        if (this.mode === "friends") this.renderStage();
      },
      onError: (err) => {
        this.setBanner("error", `${err.code}: ${err.message}`);
        if (this.mode === "friends") this.renderStage();
      },
    }, 25_000);

    this.buildShell();
    this.dealSoloDeck(randomU64String());
    this.setupKeyboardShortcuts();
    this.registerServiceWorker();
    if (hashJoin === null && this.mode === "friends") {
      this.wsClient.tryResume();
    }
    this.renderStage();
  }

  private registerServiceWorker(): void {
    if ("serviceWorker" in navigator && window.location.protocol !== "file:") {
      window.addEventListener("load", () => {
        navigator.serviceWorker.register("/sw.js").catch(() => {
          // Ignore SW registration failure in unsupported contexts.
        });
      });
    }
  }

  private applyTheme(): void {
    document.documentElement.dataset["surface"] = this.surfaceTheme;
    applyDeckCssVars(document.documentElement, this.activeDeck);
  }

  private buildShell(): void {
    clear(this.root);
    const shell = el("div", { class: "app-shell" });

    this.headerSubtitle = el("p", { class: "brand-subtitle" }, "");
    this.surfaceBtn = el(
      "button",
      {
        type: "button",
        class: "btn btn-sm",
        "aria-label": "Toggle surface theme",
      },
      "",
    );
    this.surfaceBtn.addEventListener("click", () => {
      this.surfaceTheme = this.surfaceTheme === "modern" ? "retro" : "modern";
      saveSurfaceTheme(this.surfaceTheme);
      this.applyTheme();
      this.updateHeaderMeta();
    });

    const deckBtn = el("button", { type: "button", class: "btn btn-sm" }, "Decks");
    deckBtn.addEventListener("click", () => {
      this.populateSettingsDialog();
      this.settingsDialog.showModal();
    });

    const statsBtn = el("button", { type: "button", class: "btn btn-sm" }, "Stats");
    statsBtn.addEventListener("click", () => {
      this.populateStatsDialog();
      this.statsDialog.showModal();
    });

    const rulesBtn = el("button", { type: "button", class: "btn btn-sm" }, "Rules");
    rulesBtn.addEventListener("click", () => {
      this.rulesDialog.showModal();
    });

    const header = el(
      "header",
      { class: "app-header" },
      el(
        "div",
        { class: "brand-group" },
        el("img", {
          class: "brand-icon",
          src: "/assets/icon/app-icon-1024.png",
          alt: "Better24 logo",
          width: "38",
          height: "38",
        }),
        el(
          "div",
          undefined,
          el("h1", { class: "brand-title" }, "Better24"),
          this.headerSubtitle,
        ),
      ),
      el("div", { class: "header-actions" }, this.surfaceBtn, deckBtn, statsBtn, rulesBtn),
    );

    const modes: Array<{ id: PlayMode; label: string }> = [
      { id: "solo", label: "Solo" },
      { id: "blitz", label: "Blitz" },
      { id: "bots", label: "vs Bots" },
      { id: "tabletop", label: "4-Corner" },
      { id: "friends", label: "Friends" },
    ];
    const modeUl = el("ul", { class: "mode-list" });
    for (const m of modes) {
      const btn = el(
        "button",
        {
          type: "button",
          class: "mode-tab",
          "data-mode": m.id,
          "aria-pressed": this.mode === m.id ? "true" : "false",
        },
        m.label,
      );
      btn.addEventListener("click", () => this.switchMode(m.id));
      modeUl.appendChild(el("li", undefined, btn));
    }
    const nav = el("nav", { class: "mode-nav", "aria-label": "Game Modes" }, modeUl);

    this.politeLive = el("div", {
      class: "visually-hidden",
      "aria-live": "polite",
      "aria-atomic": "true",
    });
    this.mainStage = el("main", { class: "main-stage", id: "main-stage" });

    this.settingsDialog = el("dialog", {
      class: "modal",
      closedby: "any",
      "aria-labelledby": "deck-modal-title",
    });
    installDialogLightDismissFallback(this.settingsDialog);

    this.statsDialog = el("dialog", {
      class: "modal",
      closedby: "any",
      "aria-labelledby": "stats-modal-title",
    });
    installDialogLightDismissFallback(this.statsDialog);

    this.rulesDialog = this.buildRulesDialog();
    installDialogLightDismissFallback(this.rulesDialog);

    shell.append(
      header,
      nav,
      this.politeLive,
      this.mainStage,
      this.settingsDialog,
      this.statsDialog,
      this.rulesDialog,
    );
    this.root.appendChild(shell);
    this.updateHeaderMeta();
  }

  private buildRulesDialog(): HTMLDialogElement {
    const dlg = el("dialog", {
      class: "modal",
      closedby: "any",
      "aria-labelledby": "rules-modal-title",
    });
    const closeBtn = el("button", { type: "button", class: "btn btn-sm" }, "Close");
    closeBtn.addEventListener("click", () => dlg.close());
    dlg.append(
      el(
        "div",
        { class: "modal-header" },
        el("h1", { class: "modal-title", id: "rules-modal-title" }, "How to Play Better24"),
        closeBtn,
      ),
      el("p", undefined, "Combine all 4 numbers exactly once using +, −, ×, and ÷ to reach 24."),
      el(
        "ul",
        undefined,
        el("li", undefined, "Exact Fractions: Intermediate fractions like 8 ÷ 3 = 8/3 and negatives are valid."),
        el("li", undefined, "6 & 9 Cues: Both 6 and 9 show red ink and a bottom underline for fast reading."),
        el("li", undefined, "Keyboard: 1–4 pick tiles, + − × ÷ pick operator, Backspace undoes, R resets, H reveals hint."),
        el("li", undefined, "4-Corner Tabletop: Players press corner pads or Q, P, Z, M keys to buzz in."),
      ),
    );
    return dlg;
  }

  private updateHeaderMeta(): void {
    this.headerSubtitle.textContent = `${this.activeDeck.name} • ${
      this.surfaceTheme === "modern" ? "Modern Mobile" : "Retro Tabletop"
    }`;
    this.surfaceBtn.textContent = this.surfaceTheme === "modern" ? "Retro Felt" : "Modern UI";
    const navButtons = this.root.querySelectorAll<HTMLButtonElement>(".mode-tab");
    for (const btn of navButtons) {
      btn.setAttribute("aria-pressed", btn.dataset["mode"] === this.mode ? "true" : "false");
    }
  }

  private setBanner(kind: AppBanner["kind"], text: string): void {
    this.banner = { kind, text };
    this.politeLive.textContent = text;
  }

  private clearTimers(): void {
    if (this.blitzTimerId !== null) {
      window.clearInterval(this.blitzTimerId);
      this.blitzTimerId = null;
    }
    if (this.botClaimTimerId !== null) {
      window.clearTimeout(this.botClaimTimerId);
      this.botClaimTimerId = null;
    }
    if (this.botSolveTimerId !== null) {
      window.clearTimeout(this.botSolveTimerId);
      this.botSolveTimerId = null;
    }
    if (this.tabletopTimerId !== null) {
      window.clearInterval(this.tabletopTimerId);
      this.tabletopTimerId = null;
    }
    if (this.wsTickerId !== null) {
      window.clearInterval(this.wsTickerId);
      this.wsTickerId = null;
    }
  }

  private switchMode(next: PlayMode): void {
    this.clearTimers();
    this.mode = next;
    this.banner = null;
    this.activeHint = null;
    this.selectedTileId = null;
    this.selectedOp = null;
    this.updateHeaderMeta();

    if (next === "solo") {
      this.dealSoloDeck(randomU64String());
    } else if (next === "blitz") {
      this.blitzRunning = false;
      this.blitzScore = 0;
    } else if (next === "bots") {
      this.startBotMatch();
    } else if (next === "tabletop") {
      this.tabletopScores = [0, 0, 0, 0];
      this.dealTabletopRound(randomU64String());
    } else if (next === "friends") {
      if (!this.wsClient.isOpen() && !this.wsJoinCode) {
        this.wsClient.tryResume();
      }
      this.wsTickerId = window.setInterval(() => {
        if (this.mode === "friends" && this.wsSnapshot?.phase === "playing") {
          this.renderStage();
        }
      }, 250);
    }
    this.renderStage();
  }

  private dealDeckForMode(
    seed: string,
    deckType: DeckType,
    diffFilter: ClassicDifficultyFilter,
    guaranteed: boolean,
    limit?: number,
  ): readonly DealtHand[] {
    if (deckType === "classic_1_9") {
      return dealClassicDeck(seed, diffFilter, limit).hands;
    }
    return dealPlayingCardDeck(deckType, seed, guaranteed, limit).hands;
  }

  private loadCurrentHand(): void {
    const current = this.dealtHands[this.handIdx];
    if (!current) {
      this.reducer = null;
      return;
    }
    this.reducer = createReducerState(current.hand);
    this.selectedTileId = null;
    this.selectedOp = null;
    this.activeHint = null;
    this.maxHintTierRevealed = 0;
    this.handStartedAt = performance.now();
  }

  private dealSoloDeck(seed: string): void {
    this.dealtHands = this.dealDeckForMode(
      seed,
      this.deckType,
      this.difficultyFilter,
      this.guaranteedSolvable,
      undefined,
    );
    this.handIdx = 0;
    this.banner = null;
    this.loadCurrentHand();
  }

  private advanceHand(loopSeedPrefix = ""): void {
    if (this.handIdx + 1 < this.dealtHands.length) {
      this.handIdx += 1;
      this.banner = null;
      this.loadCurrentHand();
    } else if (this.mode === "blitz" && this.blitzVariant === "daily10") {
      const elapsed = Math.round(performance.now() - this.blitzStartTime);
      this.blitzRunning = false;
      this.clearTimers();
      saveDailyProgress({
        dateKey: utcTodayKey(),
        solvedCount: this.blitzScore,
        totalMs: elapsed,
      });
      this.setBanner(
        "success",
        `Daily 10 complete! Solved ${this.blitzScore}/10 in ${(elapsed / 1000).toFixed(1)}s`,
      );
    } else {
      const nextSeed = loopSeedPrefix || randomU64String();
      this.dealtHands = this.dealDeckForMode(
        nextSeed,
        this.deckType,
        this.difficultyFilter,
        this.guaranteedSolvable,
      );
      this.handIdx = 0;
      this.banner = null;
      this.loadCurrentHand();
    }
  }

  private handleLocalTileTap(tileId: number): void {
    if (!this.reducer || this.reducer.status !== "in_progress") return;
    if (this.mode === "tabletop" && this.tabletopActivePlayer === null) return;
    if (this.selectedTileId === null) {
      this.selectedTileId = tileId;
      this.renderStage();
      return;
    }
    if (this.selectedTileId === tileId) {
      this.selectedTileId = null;
      this.renderStage();
      return;
    }
    if (this.selectedOp === null) {
      this.selectedTileId = tileId;
      this.renderStage();
      return;
    }
    try {
      const next = applyStep(this.reducer, this.selectedTileId, this.selectedOp, tileId);
      this.reducer = next;
      this.selectedTileId = null;
      this.selectedOp = null;
      this.banner = null;
      if (next.status === "solved") {
        this.onLocalHandSolved(next.tiles[0]?.expr ?? "24");
      } else if (next.status === "dead_end") {
        this.setBanner("error", `Reached ${formatRationalDisplay(next.tiles[0]!.value)} (not 24). Undo or Reset.`);
      }
    } catch (err) {
      if (err instanceof EngineError) {
        this.setBanner("error", `Invalid step: ${err.code}`);
      }
      this.selectedTileId = null;
      this.selectedOp = null;
    }
    this.renderStage();
  }

  private handleLocalExprSubmit(expr: string): void {
    const current = this.dealtHands[this.handIdx];
    if (!current) return;
    if (this.mode === "tabletop" && this.tabletopActivePlayer === null) return;
    try {
      const res = verifyExpression(current.hand, expr);
      if (res.equals24) {
        this.onLocalHandSolved(res.normalizedExpr);
      } else {
        this.setBanner("error", `${res.normalizedExpr} = ${formatRationalDisplay(res.value)} (not 24)`);
        if (this.mode === "tabletop" && this.tabletopActivePlayer !== null) {
          this.forfeitTabletopPlayer(this.tabletopActivePlayer, "Wrong expression!");
        }
      }
    } catch (err) {
      if (err instanceof EngineError) {
        this.setBanner("error", `Expression rejected: ${err.code}`);
      }
    }
    this.renderStage();
  }

  private onLocalHandSolved(expr: string): void {
    const current = this.dealtHands[this.handIdx];
    if (!current) return;
    const solveMs = Math.max(1, Math.round(performance.now() - this.handStartedAt));

    if (current.analysis.difficultyDots !== null) {
      appendTelemetryRecord({
        handKey: current.handKey,
        deckType: this.deckType,
        mathDots: current.analysis.difficultyDots,
        solveMs,
        hintsUsed: this.maxHintTierRevealed,
        solved: true,
      });
    }

    if (this.mode === "solo") {
      this.soloSolved += 1;
      this.soloAttempts += 1;
      this.setBanner("success", `Solved in ${(solveMs / 1000).toFixed(1)}s: ${expr} = 24`);
    } else if (this.mode === "blitz") {
      this.blitzScore += 1;
      this.setBanner("success", `24! (${expr}) — Score: ${this.blitzScore}`);
      this.advanceHand();
    } else if (this.mode === "bots") {
      this.clearTimers();
      this.botHumanScore += 1;
      this.botStatusText = `You beat the ${this.botSkill} bot in ${(solveMs / 1000).toFixed(1)}s!`;
      this.setBanner("success", `${expr} = 24 — Point to You!`);
    } else if (this.mode === "tabletop" && this.tabletopActivePlayer !== null) {
      const p = this.tabletopActivePlayer;
      this.clearTimers();
      this.tabletopActivePlayer = null;
      this.tabletopScores[p] = (this.tabletopScores[p] ?? 0) + 1;
      this.setBanner("success", `Player ${p + 1} solved: ${expr} = 24 (+1 pt)`);
    }
  }

  private handleClaimNoSolution(): void {
    const current = this.dealtHands[this.handIdx];
    if (!current) return;
    if (!current.analysis.solvable) {
      if (this.mode === "solo") {
        this.soloSolved += 1;
        this.soloAttempts += 1;
      } else if (this.mode === "blitz") {
        this.blitzScore += 2;
        this.advanceHand();
      } else if (this.mode === "tabletop" && this.tabletopActivePlayer !== null) {
        const p = this.tabletopActivePlayer;
        this.clearTimers();
        this.tabletopActivePlayer = null;
        this.tabletopScores[p] = (this.tabletopScores[p] ?? 0) + 2;
      }
      this.setBanner("success", "Correct! No solution exists for this hand.");
    } else {
      if (this.mode === "tabletop" && this.tabletopActivePlayer !== null) {
        this.forfeitTabletopPlayer(this.tabletopActivePlayer, "A solution exists!");
      } else {
        this.setBanner("error", "A solution exists for this hand — keep trying!");
      }
    }
    this.renderStage();
  }

  private handleLocalHint(): void {
    const current = this.dealtHands[this.handIdx];
    if (!current) return;
    const nextTier = Math.min(3, this.maxHintTierRevealed + 1) as 1 | 2 | 3;
    this.maxHintTierRevealed = nextTier;
    const hint = getHint(current.analysis, nextTier);
    this.activeHint = hint;
    this.setBanner("hint", `Hint ${nextTier}/3: ${hint.message}`);
    this.renderStage();
  }

  // --- Blitz ---

  private startBlitz(variant: "sprint3m" | "daily10"): void {
    this.clearTimers();
    this.blitzVariant = variant;
    this.blitzScore = 0;
    this.blitzRunning = true;
    this.blitzStartTime = performance.now();
    this.banner = null;

    if (variant === "daily10") {
      this.deckType = "classic_1_9";
      this.dealtHands = dealClassicDeck(dailySeedForDate(utcTodayKey()), "all", 10).hands;
      this.handIdx = 0;
      this.loadCurrentHand();
    } else {
      this.dealtHands = this.dealDeckForMode(
        randomU64String(),
        this.deckType,
        this.difficultyFilter,
        this.guaranteedSolvable,
      );
      this.handIdx = 0;
      this.loadCurrentHand();
      this.blitzEndsAt = performance.now() + 180_000;
    }

    this.blitzTimerId = window.setInterval(() => {
      if (this.mode !== "blitz" || !this.blitzRunning) return;
      if (this.blitzVariant === "sprint3m" && performance.now() >= this.blitzEndsAt) {
        this.blitzRunning = false;
        this.clearTimers();
        this.setBanner("success", `Time's up! 3-Minute Blitz final score: ${this.blitzScore}`);
      }
      this.renderStage();
    }, 250);
    this.renderStage();
  }

  // --- Bots ---

  private startBotMatch(): void {
    this.botRound = 0;
    this.botHumanScore = 0;
    this.botCpuScore = 0;
    this.dealtHands = this.dealDeckForMode(randomU64String(), this.deckType, this.difficultyFilter, true, 10);
    this.handIdx = 0;
    this.startBotRound();
  }

  private startBotRound(): void {
    this.clearTimers();
    this.botRound += 1;
    this.loadCurrentHand();
    const current = this.dealtHands[this.handIdx];
    if (!current) return;
    const dec = simulateBotDecision(randomU64String(), current.hand, this.botSkill);
    this.botDecision = dec;
    this.botStatusText = `${this.botSkill.toUpperCase()} bot is scanning the cards...`;

    if (dec.willSolve) {
      this.botClaimTimerId = window.setTimeout(() => {
        if (this.mode !== "bots" || this.reducer?.status === "solved") return;
        this.botStatusText = `${this.botSkill.toUpperCase()} bot buzzed in! Solving...`;
        this.renderStage();

        this.botSolveTimerId = window.setTimeout(() => {
          if (this.mode !== "bots" || this.reducer?.status === "solved") return;
          this.botCpuScore += 1;
          const expr = dec.chosenSolution?.expr ?? "24";
          this.botStatusText = `${this.botSkill.toUpperCase()} bot solved: ${expr} = 24`;
          this.setBanner("error", `Bot wins round ${this.botRound}: ${expr} = 24`);
          this.reducer = null;
          this.renderStage();
        }, dec.solveDurationMs);
      }, dec.claimTimeMs);
    } else {
      this.botStatusText = `${this.botSkill.toUpperCase()} bot is stumped on this hand.`;
    }
  }

  // --- 4-Corner Tabletop ---

  private dealTabletopRound(seed: string): void {
    this.clearTimers();
    this.dealtHands = this.dealDeckForMode(seed, this.deckType, this.difficultyFilter, true, 1);
    this.handIdx = 0;
    this.tabletopLockedOut.clear();
    this.tabletopActivePlayer = null;
    this.loadCurrentHand();
  }

  private buzzTabletopPlayer(playerIdx: number): void {
    if (this.mode !== "tabletop") return;
    if (playerIdx >= this.tabletopPlayerCount) return;
    if (this.tabletopActivePlayer !== null || this.tabletopLockedOut.has(playerIdx)) return;
    if (!this.reducer || this.reducer.status === "solved") return;

    this.tabletopActivePlayer = playerIdx;
    this.reducer = resetReducerState(this.reducer);
    this.selectedTileId = null;
    this.selectedOp = null;
    this.tabletopShotClockEndsAt = performance.now() + 15_000;
    this.setBanner("info", `Player ${playerIdx + 1} buzzed in! 15s to solve.`);

    this.tabletopTimerId = window.setInterval(() => {
      if (this.mode !== "tabletop" || this.tabletopActivePlayer === null) return;
      if (performance.now() >= this.tabletopShotClockEndsAt) {
        this.forfeitTabletopPlayer(this.tabletopActivePlayer, "Shot clock expired!");
      }
      this.renderStage();
    }, 200);
    this.renderStage();
  }

  private forfeitTabletopPlayer(playerIdx: number, reason: string): void {
    this.clearTimers();
    this.tabletopLockedOut.add(playerIdx);
    this.tabletopActivePlayer = null;
    if (this.reducer) {
      this.reducer = resetReducerState(this.reducer);
    }
    this.selectedTileId = null;
    this.selectedOp = null;
    if (this.tabletopLockedOut.size >= this.tabletopPlayerCount) {
      const current = this.dealtHands[this.handIdx];
      const sol = current?.analysis.preferredSolution?.expr ?? "No solution";
      this.setBanner("error", `All players locked out! Solution: ${sol}`);
    } else {
      this.setBanner("error", `Player ${playerIdx + 1}: ${reason} Remaining players can buzz.`);
    }
  }

  // --- Keyboard Shortcuts ---

  private setupKeyboardShortcuts(): void {
    window.addEventListener("keydown", (ev) => {
      if (this.settingsDialog.open || this.statsDialog.open || this.rulesDialog.open) return;
      const target = ev.target as HTMLElement | null;
      if (target && (target.tagName === "INPUT" || target.tagName === "TEXTAREA" || target.tagName === "SELECT")) {
        return;
      }

      if (this.mode === "tabletop" && this.tabletopActivePlayer === null) {
        const keyMap: Record<string, number> = { q: 0, p: 1, z: 2, m: 3 };
        const pIdx = keyMap[ev.key.toLowerCase()];
        if (pIdx !== undefined) {
          ev.preventDefault();
          this.buzzTabletopPlayer(pIdx);
          return;
        }
      }

      if (this.mode === "friends") {
        this.handleFriendsKeyboard(ev);
        return;
      }

      if (!this.reducer) return;
      if (ev.key >= "1" && ev.key <= "4") {
        const idx = Number(ev.key) - 1;
        const tile = this.reducer.tiles[idx];
        if (tile) {
          ev.preventDefault();
          this.handleLocalTileTap(tile.id);
        }
      } else if (ev.key === "+" || ev.key === "-" || ev.key === "*" || ev.key === "/") {
        const opMap: Record<string, Op> = { "+": "add", "-": "sub", "*": "mul", "/": "div" };
        ev.preventDefault();
        this.selectedOp = opMap[ev.key]!;
        this.renderStage();
      } else if (ev.key === "Backspace") {
        ev.preventDefault();
        this.reducer = undoStep(this.reducer);
        this.selectedTileId = null;
        this.selectedOp = null;
        this.renderStage();
      } else if (ev.key.toLowerCase() === "r") {
        ev.preventDefault();
        this.reducer = resetReducerState(this.reducer);
        this.selectedTileId = null;
        this.selectedOp = null;
        this.renderStage();
      } else if (ev.key.toLowerCase() === "h" && this.mode === "solo") {
        ev.preventDefault();
        this.handleLocalHint();
      }
    });
  }

  private handleFriendsKeyboard(ev: KeyboardEvent): void {
    const snap = this.wsSnapshot;
    if (!snap || snap.phase !== "playing" || !snap.myReducer) return;
    if (snap.mode === "claim_lock" && snap.claim?.seatId !== snap.mySeatId) return;
    if (ev.key >= "1" && ev.key <= "4") {
      const tile = snap.myReducer.tiles[Number(ev.key) - 1];
      if (tile) {
        ev.preventDefault();
        this.handleWsTileTap(tile.id);
      }
    } else if (ev.key === "+" || ev.key === "-" || ev.key === "*" || ev.key === "/") {
      const opMap: Record<string, Op> = { "+": "add", "-": "sub", "*": "mul", "/": "div" };
      ev.preventDefault();
      this.wsSelectedOp = opMap[ev.key]!;
      this.renderStage();
    } else if (ev.key === "Backspace" && snap.myReducer.canUndo) {
      ev.preventDefault();
      this.wsClient.undoStep({
        roundId: snap.roundId,
        ...(snap.claim ? { claimId: snap.claim.claimId } : {}),
        expectedRevision: snap.myReducer.revision,
      });
    } else if (ev.key.toLowerCase() === "r") {
      ev.preventDefault();
      this.wsClient.resetReducer({
        roundId: snap.roundId,
        ...(snap.claim ? { claimId: snap.claim.claimId } : {}),
        expectedRevision: snap.myReducer.revision,
      });
    }
  }

  // --- Dialogs ---

  private populateSettingsDialog(): void {
    clear(this.settingsDialog);
    const closeBtn = el("button", { type: "button", class: "btn btn-sm" }, "Done");
    closeBtn.addEventListener("click", () => this.settingsDialog.close());

    const grid = el("div", { class: "deck-picker-grid" });
    for (const deck of this.manifest.decks) {
      const isSelected = deck.id === this.activeDeck.id;
      const btn = el(
        "button",
        {
          type: "button",
          class: "deck-card-option",
          "aria-pressed": isSelected ? "true" : "false",
        },
        el("img", {
          class: "deck-thumb",
          src: `/assets/decks/${deck.backImage}`,
          alt: "",
          width: "44",
          height: "44",
        }),
        el(
          "div",
          undefined,
          el("div", undefined, deck.name),
          el("div", { class: "brand-subtitle" }, deck.tagline),
        ),
      );
      btn.addEventListener("click", () => {
        this.activeDeck = deck;
        saveDeckId(deck.id);
        this.applyTheme();
        this.updateHeaderMeta();
        this.populateSettingsDialog();
        this.renderStage();
      });
      grid.appendChild(btn);
    }

    this.settingsDialog.append(
      el(
        "div",
        { class: "modal-header" },
        el("h1", { class: "modal-title", id: "deck-modal-title" }, "Deck & Surface Themes"),
        closeBtn,
      ),
      grid,
    );
  }

  private populateStatsDialog(): void {
    clear(this.statsDialog);
    const closeBtn = el("button", { type: "button", class: "btn btn-sm" }, "Close");
    closeBtn.addEventListener("click", () => this.statsDialog.close());

    const records = loadTelemetryRecords();
    const summary = summarizeTelemetry(records);

    const clearBtn = el("button", { type: "button", class: "btn btn-sm btn-danger" }, "Reset Local Stats");
    clearBtn.addEventListener("click", () => {
      clearTelemetryRecords();
      this.populateStatsDialog();
    });

    const content: HTMLElement[] = [
      el(
        "div",
        { class: "modal-header" },
        el("h1", { class: "modal-title", id: "stats-modal-title" }, "Anonymous Solve Telemetry"),
        closeBtn,
      ),
      el(
        "p",
        { class: "brand-subtitle" },
        `${records.length} local solve records stored in your browser (zero PII, integer-only drift math).`,
      ),
    ];

    if (summary.tiers.length === 0) {
      content.push(el("p", undefined, "Solve hands in Solo mode to track tier medians and empirical drift."));
    } else {
      const tbody = el("tbody");
      for (const t of summary.tiers) {
        tbody.appendChild(
          el(
            "tr",
            undefined,
            el("td", undefined, t.deckType),
            el("td", undefined, `${t.mathDots} dot`),
            el("td", undefined, `${t.solveRate.solved}/${t.solveRate.attempts}`),
            el("td", undefined, t.medianSolveMs !== null ? `${t.medianSolveMs} ms` : "—"),
          ),
        );
      }
      content.push(
        el(
          "div",
          { class: "table-scroll", tabindex: "0", role: "region", "aria-label": "Tier medians" },
          el(
            "table",
            { class: "stats-table" },
            el("caption", undefined, "Solve-Time Medians by Deck & Difficulty"),
            el(
              "thead",
              undefined,
              el(
                "tr",
                undefined,
                el("th", { scope: "col" }, "Deck"),
                el("th", { scope: "col" }, "Dots"),
                el("th", { scope: "col" }, "Solved"),
                el("th", { scope: "col" }, "Median"),
              ),
            ),
            tbody,
          ),
        ),
      );
    }
    content.push(el("div", { class: "controls-row mt-sm" }, clearBtn));
    this.statsDialog.append(...content);
  }

  // --- Shared Card + Workbench Rendering ---

  private renderDealtHandCard(dealt: DealtHand, hideDots = false): HTMLElement {
    const dots = hideDots ? null : dealt.analysis.difficultyDots;
    if (isClassicDealt(dealt)) {
      return renderClassicSquareCard(
        dealt.slots,
        dots,
        this.activeDeck,
        this.manifest.accessibility.sixNineUnderline,
      );
    }
    return renderPlayingCardsRow(
      dealt.cards,
      dots,
      this.activeDeck,
      this.manifest.accessibility.sixNineUnderline,
    );
  }

  private renderLocalWorkbench(interactive: boolean): HTMLElement {
    const wb = el("div", { class: "workbench" });
    const current = this.dealtHands[this.handIdx];
    const r = this.reducer;

    if (r && r.status !== "solved") {
      const tilesGrid = el("div", { class: "tiles-grid" });
      for (const tile of r.tiles) {
        const btn = el(
          "button",
          {
            type: "button",
            class: `tile-btn${tile.isDerived ? " is-derived" : ""}${
              this.selectedTileId === tile.id ? " is-selected" : ""
            }`,
            disabled: !interactive,
          },
          el("span", undefined, formatRationalDisplay(tile.value)),
          tile.isDerived ? el("span", { class: "tile-expr" }, tile.expr) : null,
        );
        btn.addEventListener("click", () => this.handleLocalTileTap(tile.id));
        tilesGrid.appendChild(btn);
      }
      wb.appendChild(tilesGrid);

      const opsRow = el("div", { class: "ops-row" });
      for (const op of ["add", "sub", "mul", "div"] as const) {
        const opBtn = el(
          "button",
          {
            type: "button",
            class: "op-btn",
            "aria-pressed": this.selectedOp === op ? "true" : "false",
            "aria-label": op,
            disabled: !interactive,
          },
          opSymbol(op),
        );
        opBtn.addEventListener("click", () => {
          this.selectedOp = this.selectedOp === op ? null : op;
          this.renderStage();
        });
        opsRow.appendChild(opBtn);
      }
      wb.appendChild(opsRow);
    }

    const controls = el("div", { class: "controls-row" });
    const undoBtn = el(
      "button",
      {
        type: "button",
        class: "btn",
        disabled: !interactive || !r || r.history.length === 0,
      },
      "Undo",
    );
    undoBtn.addEventListener("click", () => {
      if (!this.reducer) return;
      this.reducer = undoStep(this.reducer);
      this.selectedTileId = null;
      this.selectedOp = null;
      this.renderStage();
    });

    const resetBtn = el(
      "button",
      { type: "button", class: "btn", disabled: !interactive || !r },
      "Reset",
    );
    resetBtn.addEventListener("click", () => {
      if (!this.reducer) return;
      this.reducer = resetReducerState(this.reducer);
      this.selectedTileId = null;
      this.selectedOp = null;
      this.renderStage();
    });

    controls.append(undoBtn, resetBtn);

    if (this.mode === "solo" && current) {
      const hintBtn = el("button", { type: "button", class: "btn" }, `Hint (${this.maxHintTierRevealed}/3)`);
      hintBtn.addEventListener("click", () => this.handleLocalHint());
      controls.appendChild(hintBtn);
    }

    if (!this.guaranteedSolvable && this.deckType !== "classic_1_9" && current) {
      const noSolBtn = el(
        "button",
        { type: "button", class: "btn btn-danger", disabled: !interactive },
        "No Solution",
      );
      noSolBtn.addEventListener("click", () => this.handleClaimNoSolution());
      controls.appendChild(noSolBtn);
    }

    const exprToggle = el("button", { type: "button", class: "btn" }, "Type Expr");
    exprToggle.addEventListener("click", () => {
      this.showExprInput = !this.showExprInput;
      this.renderStage();
    });
    controls.appendChild(exprToggle);

    if (this.mode === "solo" || this.mode === "bots" || this.mode === "tabletop") {
      const nextBtn = el("button", { type: "button", class: "btn btn-primary" }, "Next Hand");
      nextBtn.addEventListener("click", () => {
        if (this.mode === "bots") {
          if (this.handIdx + 1 >= this.dealtHands.length) {
            this.startBotMatch();
          } else {
            this.handIdx += 1;
            this.banner = null;
            this.startBotRound();
          }
        } else if (this.mode === "tabletop") {
          this.dealTabletopRound(randomU64String());
          this.banner = null;
        } else {
          this.advanceHand();
        }
        this.renderStage();
      });
      controls.appendChild(nextBtn);
    }

    wb.appendChild(controls);

    if (this.showExprInput && interactive) {
      const input = el("input", {
        type: "text",
        class: "text-input",
        maxlength: "128",
        placeholder: "e.g. 8 / (3 - 8 / 3)",
        "aria-label": "Direct math expression",
      }) as HTMLInputElement;
      const submitBtn = el("button", { type: "submit", class: "btn btn-primary" }, "Check");
      const form = el("form", { class: "expr-form" }, input, submitBtn);
      form.addEventListener("submit", (e) => {
        e.preventDefault();
        this.handleLocalExprSubmit(input.value);
      });
      wb.appendChild(form);
    }

    return wb;
  }

  private renderDeckConfigToolbar(allowFilter: boolean, allowAuthentic: boolean): HTMLElement {
    const deckSelect = el(
      "select",
      { class: "select-input", "aria-label": "Card Deck Mode" },
      el("option", { value: "classic_1_9", selected: this.deckType === "classic_1_9" }, "Classic 1–9"),
      el(
        "option",
        { value: "playing_cards_a10", selected: this.deckType === "playing_cards_a10" },
        "Playing Cards A–10",
      ),
      el(
        "option",
        { value: "playing_cards_ak", selected: this.deckType === "playing_cards_ak" },
        "Playing Cards A–K",
      ),
    ) as HTMLSelectElement;
    deckSelect.addEventListener("change", () => {
      this.deckType = deckSelect.value as DeckType;
      if (this.mode === "solo") this.dealSoloDeck(randomU64String());
      else if (this.mode === "bots") this.startBotMatch();
      else if (this.mode === "tabletop") this.dealTabletopRound(randomU64String());
      this.renderStage();
    });

    const group = el("div", { class: "toolbar-group" }, deckSelect);

    if (allowFilter && this.deckType === "classic_1_9") {
      const filterSelect = el(
        "select",
        { class: "select-input", "aria-label": "Difficulty Filter" },
        el("option", { value: "all", selected: this.difficultyFilter === "all" }, "All Difficulties"),
        el("option", { value: "1", selected: this.difficultyFilter === 1 }, "1 Dot (Easy)"),
        el("option", { value: "2", selected: this.difficultyFilter === 2 }, "2 Dots (Medium)"),
        el("option", { value: "3", selected: this.difficultyFilter === 3 }, "3 Dots (Hard)"),
      ) as HTMLSelectElement;
      filterSelect.addEventListener("change", () => {
        const val = filterSelect.value;
        this.difficultyFilter = val === "all" ? "all" : (Number(val) as 1 | 2 | 3);
        if (this.mode === "solo") this.dealSoloDeck(randomU64String());
        else if (this.mode === "bots") this.startBotMatch();
        else if (this.mode === "tabletop") this.dealTabletopRound(randomU64String());
        this.renderStage();
      });
      group.appendChild(filterSelect);
    }

    if (allowAuthentic && this.deckType !== "classic_1_9") {
      const cb = el("input", {
        type: "checkbox",
        id: "authentic-deal-toggle",
        checked: !this.guaranteedSolvable,
      }) as HTMLInputElement;
      cb.addEventListener("change", () => {
        this.guaranteedSolvable = !cb.checked;
        if (this.mode === "solo") this.dealSoloDeck(randomU64String());
        this.renderStage();
      });
      group.appendChild(
        el("label", { class: "field-label", for: "authentic-deal-toggle" }, cb, "Authentic (No-Sol)"),
      );
    }

    return group;
  }

  private renderBanner(): HTMLElement | null {
    if (!this.banner) return null;
    const cls =
      this.banner.kind === "success"
        ? "is-success"
        : this.banner.kind === "error"
          ? "is-error"
          : this.banner.kind === "hint"
            ? "is-hint"
            : "";
    return el("div", { class: `status-banner ${cls}` }, this.banner.text);
  }

  // --- Mode Renderers ---

  private renderStage(): void {
    clear(this.mainStage);
    if (this.mode === "solo") this.renderSolo();
    else if (this.mode === "blitz") this.renderBlitz();
    else if (this.mode === "bots") this.renderBots();
    else if (this.mode === "tabletop") this.renderTabletop();
    else this.renderFriends();
  }

  private renderSolo(): void {
    const newDeckBtn = el("button", { type: "button", class: "btn btn-sm" }, "Shuffle New Deck");
    newDeckBtn.addEventListener("click", () => {
      this.dealSoloDeck(randomU64String());
      this.renderStage();
    });

    const topBar = el(
      "div",
      { class: "panel toolbar" },
      this.renderDeckConfigToolbar(true, true),
      el(
        "div",
        { class: "toolbar-group" },
        el("span", { class: "brand-subtitle" }, `Hand ${this.handIdx + 1}/${this.dealtHands.length} • Solved ${this.soloSolved}`),
        newDeckBtn,
      ),
    );
    this.mainStage.appendChild(topBar);

    const b = this.renderBanner();
    if (b) this.mainStage.appendChild(b);

    const current = this.dealtHands[this.handIdx];
    if (current) {
      this.mainStage.appendChild(
        el(
          "div",
          { class: "panel card-arena" },
          this.renderDealtHandCard(current, !this.guaranteedSolvable && this.deckType !== "classic_1_9"),
          this.renderLocalWorkbench(this.reducer?.status !== "solved"),
        ),
      );
    }
  }

  private renderBlitz(): void {
    const dailyKey = utcTodayKey();
    const dailySaved = loadDailyProgress(dailyKey);
    const sprintBtn = el("button", { type: "button", class: "btn btn-primary btn-sm" }, "Start 3-Min Sprint");
    sprintBtn.addEventListener("click", () => this.startBlitz("sprint3m"));

    const dailyBtn = el("button", { type: "button", class: "btn btn-sm" }, `Daily 10 (${dailyKey})`);
    dailyBtn.addEventListener("click", () => this.startBlitz("daily10"));

    const remainingText =
      this.blitzRunning && this.blitzVariant === "sprint3m"
        ? `${Math.max(0, Math.ceil((this.blitzEndsAt - performance.now()) / 1000))}s left`
        : this.blitzRunning && this.blitzVariant === "daily10"
          ? `Card ${this.handIdx + 1}/10`
          : dailySaved
            ? `Today's Daily: ${dailySaved.solvedCount}/10 (${(dailySaved.totalMs / 1000).toFixed(1)}s)`
            : "Ready";

    this.mainStage.appendChild(
      el(
        "div",
        { class: "panel toolbar" },
        this.renderDeckConfigToolbar(true, false),
        el(
          "div",
          { class: "toolbar-group" },
          el("strong", undefined, `Score: ${this.blitzScore} • ${remainingText}`),
          sprintBtn,
          dailyBtn,
        ),
      ),
    );

    const b = this.renderBanner();
    if (b) this.mainStage.appendChild(b);

    const current = this.dealtHands[this.handIdx];
    if (this.blitzRunning && current) {
      const skipBtn = el("button", { type: "button", class: "btn btn-sm" }, "Skip Card");
      skipBtn.addEventListener("click", () => {
        this.advanceHand();
        this.renderStage();
      });
      this.mainStage.appendChild(
        el(
          "div",
          { class: "panel card-arena" },
          this.renderDealtHandCard(current),
          this.renderLocalWorkbench(true),
          skipBtn,
        ),
      );
    }
  }

  private renderBots(): void {
    const skillSelect = el(
      "select",
      { class: "select-input", "aria-label": "Bot Difficulty" },
      el("option", { value: "easy", selected: this.botSkill === "easy" }, "Bot: Easy"),
      el("option", { value: "medium", selected: this.botSkill === "medium" }, "Bot: Medium"),
      el("option", { value: "hard", selected: this.botSkill === "hard" }, "Bot: Hard"),
      el("option", { value: "master", selected: this.botSkill === "master" }, "Bot: Master"),
    ) as HTMLSelectElement;
    skillSelect.addEventListener("change", () => {
      this.botSkill = skillSelect.value as BotSkillLevel;
      this.startBotMatch();
      this.renderStage();
    });

    this.mainStage.appendChild(
      el(
        "div",
        { class: "panel toolbar" },
        el("div", { class: "toolbar-group" }, this.renderDeckConfigToolbar(true, false), skillSelect),
        el(
          "strong",
          undefined,
          `Round ${this.botRound}/10 • You ${this.botHumanScore} – ${this.botCpuScore} Bot`,
        ),
      ),
    );

    this.mainStage.appendChild(el("div", { class: "status-bar" }, el("span", undefined, this.botStatusText)));
    const b = this.renderBanner();
    if (b) this.mainStage.appendChild(b);

    const current = this.dealtHands[this.handIdx];
    if (current) {
      this.mainStage.appendChild(
        el(
          "div",
          { class: "panel card-arena" },
          this.renderDealtHandCard(current),
          this.renderLocalWorkbench(this.reducer !== null && this.reducer.status !== "solved"),
        ),
      );
    }
  }

  private renderTabletop(): void {
    const pCountSelect = el(
      "select",
      { class: "select-input", "aria-label": "Player Count" },
      el("option", { value: "2", selected: this.tabletopPlayerCount === 2 }, "2 Players"),
      el("option", { value: "3", selected: this.tabletopPlayerCount === 3 }, "3 Players"),
      el("option", { value: "4", selected: this.tabletopPlayerCount === 4 }, "4 Players"),
    ) as HTMLSelectElement;
    pCountSelect.addEventListener("change", () => {
      this.tabletopPlayerCount = Number(pCountSelect.value) as 2 | 3 | 4;
      this.tabletopScores = [0, 0, 0, 0];
      this.dealTabletopRound(randomU64String());
      this.renderStage();
    });

    const nextDealBtn = el("button", { type: "button", class: "btn btn-sm btn-primary" }, "Deal Next");
    nextDealBtn.addEventListener("click", () => {
      this.dealTabletopRound(randomU64String());
      this.banner = null;
      this.renderStage();
    });

    this.mainStage.appendChild(
      el(
        "div",
        { class: "panel toolbar" },
        el("div", { class: "toolbar-group" }, this.renderDeckConfigToolbar(true, false), pCountSelect),
        nextDealBtn,
      ),
    );

    const b = this.renderBanner();
    if (b) this.mainStage.appendChild(b);

    const keys = ["Q", "P", "Z", "M"];
    const makePad = (idx: number, isTop: boolean): HTMLElement => {
      if (idx >= this.tabletopPlayerCount) {
        return el("div", { class: "buzzer-pad buzzer-empty" }, "Seat Empty");
      }
      const isActive = this.tabletopActivePlayer === idx;
      const isLocked = this.tabletopLockedOut.has(idx);
      const remSec = isActive
        ? ` • ${Math.max(0, Math.ceil((this.tabletopShotClockEndsAt - performance.now()) / 1000))}s`
        : "";
      const pad = el(
        "button",
        {
          type: "button",
          class: `buzzer-pad${isTop ? " is-top" : ""}${isActive ? " is-active" : ""}${isLocked ? " is-locked" : ""}`,
          disabled: this.tabletopActivePlayer !== null || isLocked || this.reducer?.status === "solved",
        },
        el("span", undefined, `P${idx + 1} (${keys[idx]}) • ${this.tabletopScores[idx]} pts${remSec}`),
        el("span", { class: "buzzer-sub" }, isActive ? "SOLVING" : isLocked ? "Locked Out" : "Tap to Buzz"),
      );
      pad.addEventListener("click", () => this.buzzTabletopPlayer(idx));
      return pad;
    };

    const current = this.dealtHands[this.handIdx];
    const centerArena = el("div", { class: "panel card-arena" });
    if (current) {
      centerArena.appendChild(this.renderDealtHandCard(current));
      if (this.tabletopActivePlayer !== null || this.reducer?.status === "solved") {
        centerArena.appendChild(this.renderLocalWorkbench(this.tabletopActivePlayer !== null));
      } else {
        centerArena.appendChild(
          el("p", { class: "brand-subtitle" }, "Buzz any corner pad (or press Q / P / Z / M) to claim the 15s clock!"),
        );
      }
    }

    this.mainStage.appendChild(
      el(
        "div",
        { class: "tabletop-arena" },
        el("div", { class: "corner-row" }, makePad(0, true), makePad(1, true)),
        centerArena,
        el("div", { class: "corner-row" }, makePad(2, false), makePad(3, false)),
      ),
    );
  }

  // --- Friends Multiplayer Mode ---

  private handleWsTileTap(tileId: number): void {
    const snap = this.wsSnapshot;
    if (!snap || !snap.myReducer || snap.myReducer.status !== "in_progress") return;
    if (snap.mode === "claim_lock" && snap.claim?.seatId !== snap.mySeatId) return;

    if (this.wsSelectedTileId === null) {
      this.wsSelectedTileId = tileId;
      this.renderStage();
      return;
    }
    if (this.wsSelectedTileId === tileId) {
      this.wsSelectedTileId = null;
      this.renderStage();
      return;
    }
    if (this.wsSelectedOp === null) {
      this.wsSelectedTileId = tileId;
      this.renderStage();
      return;
    }

    this.wsClient.applyStep({
      roundId: snap.roundId,
      ...(snap.claim ? { claimId: snap.claim.claimId } : {}),
      expectedRevision: snap.myReducer.revision,
      leftTileId: this.wsSelectedTileId,
      op: this.wsSelectedOp,
      rightTileId: tileId,
    });
    this.wsSelectedTileId = null;
    this.wsSelectedOp = null;
  }

  private renderFriends(): void {
    const b = this.renderBanner();
    if (b) this.mainStage.appendChild(b);

    const snap = this.wsSnapshot;
    if (!snap || this.wsStatus === "disconnected") {
      this.renderFriendsLobby();
      return;
    }

    const inviteSecret = this.wsClient.getInviteSecret();
    const copyBtn = el("button", { type: "button", class: "btn btn-sm" }, "Copy Invite Link");
    copyBtn.addEventListener("click", () => {
      if (!inviteSecret) {
        this.setBanner("error", "Invite secret unavailable on resumed session.");
        this.renderStage();
        return;
      }
      const url = `${window.location.origin}/#join=${snap.roomCode}:${inviteSecret}`;
      navigator.clipboard?.writeText(url).then(
        () => {
          this.setBanner("success", `Copied invite link for room ${snap.roomCode}!`);
          this.renderStage();
        },
        () => {
          this.setBanner("info", `Share code ${snap.roomCode} & secret ${inviteSecret}`);
          this.renderStage();
        },
      );
    });

    const leaveBtn = el("button", { type: "button", class: "btn btn-sm btn-danger" }, "Leave");
    leaveBtn.addEventListener("click", () => {
      this.wsClient.leaveRoom();
      this.wsSnapshot = null;
      this.renderStage();
    });

    this.mainStage.appendChild(
      el(
        "div",
        { class: "panel toolbar" },
        el(
          "div",
          { class: "toolbar-group" },
          el("strong", undefined, `Room ${snap.roomCode}`),
          el("span", { class: "brand-subtitle" }, `${snap.mode === "claim_lock" ? "Claim & Lock" : "Simultaneous"} • Target ${snap.targetScore}`),
        ),
        el("div", { class: "toolbar-group" }, copyBtn, leaveBtn),
      ),
    );

    const seatList = el("ul", { class: "seat-list" });
    for (const seat of snap.seats) {
      const isMe = seat.seatId === snap.mySeatId;
      const isClaiming = snap.claim?.seatId === seat.seatId;
      const isHost = snap.hostSeatId === seat.seatId;
      const pill = el(
        "li",
        {
          class: `seat-pill${isMe ? " is-me" : ""}${isClaiming ? " is-claiming" : ""}${
            seat.forfeited ? " is-forfeited" : ""
          }`,
        },
        `${isHost ? "★ " : ""}${seat.nickname}: ${seat.score}${!seat.connected ? " (offline)" : ""}`,
      );
      seatList.appendChild(pill);
    }
    this.mainStage.appendChild(el("div", { class: "panel" }, seatList));

    const isHost = snap.hostSeatId === snap.mySeatId;

    if (snap.phase === "lobby" || snap.phase === "finished") {
      const box = el("div", { class: "panel card-arena" });
      if (snap.phase === "finished" && snap.lastRoundResult) {
        box.appendChild(
          el("h2", undefined, `Match Finished! Final Round: ${snap.lastRoundResult.sampleSolution ?? ""}`),
        );
      } else {
        box.appendChild(el("p", undefined, "Waiting for host to start the match..."));
      }
      if (isHost) {
        const startBtn = el(
          "button",
          { type: "button", class: "btn btn-primary" },
          snap.phase === "finished" ? "Play Again" : "Start Match",
        );
        startBtn.addEventListener("click", () => this.wsClient.startGame());
        box.appendChild(startBtn);
      }
      this.mainStage.appendChild(box);
      return;
    }

    if (snap.phase === "round_end" && snap.lastRoundResult) {
      const res = snap.lastRoundResult;
      const winner = snap.seats.find((s) => s.seatId === res.winnerSeatId);
      const box = el(
        "div",
        { class: "panel card-arena" },
        el(
          "h2",
          undefined,
          winner ? `${winner.nickname} won Round ${snap.roundNumber}!` : `Round ${snap.roundNumber} Ended (${res.outcome})`,
        ),
        res.winningExpr
          ? el("p", undefined, `Winning solution: ${res.winningExpr} = 24`)
          : res.sampleSolution
            ? el("p", undefined, `Sample solution: ${res.sampleSolution} = 24`)
            : el("p", undefined, "This hand had no solution."),
      );
      if (isHost) {
        const nextBtn = el("button", { type: "button", class: "btn btn-primary" }, "Next Round");
        nextBtn.addEventListener("click", () => this.wsClient.nextRound());
        box.appendChild(nextBtn);
      }
      this.mainStage.appendChild(box);
      return;
    }

    // Active playing phase
    const arena = el("div", { class: "panel card-arena" });
    arena.appendChild(
      el(
        "div",
        { class: "brand-subtitle" },
        `Round ${snap.roundNumber}/${snap.totalHands} • ${Math.ceil(snap.roundRemainingMs / 1000)}s left`,
      ),
    );

    if (snap.slots) {
      arena.appendChild(
        renderClassicSquareCard(
          snap.slots,
          snap.difficultyDots,
          this.activeDeck,
          this.manifest.accessibility.sixNineUnderline,
        ),
      );
    } else if (snap.cards) {
      arena.appendChild(
        renderPlayingCardsRow(
          snap.cards,
          snap.difficultyDots,
          this.activeDeck,
          this.manifest.accessibility.sixNineUnderline,
        ),
      );
    }

    const meForfeited = snap.forfeitedSeatIds.includes(snap.mySeatId);
    const canEditReducer =
      !meForfeited &&
      (snap.mode === "simultaneous" || snap.claim?.seatId === snap.mySeatId);

    if (snap.mode === "claim_lock") {
      if (snap.claim) {
        const claimer = snap.seats.find((s) => s.seatId === snap.claim?.seatId);
        arena.appendChild(
          el(
            "div",
            { class: "status-banner is-hint" },
            `${claimer?.nickname ?? "Player"} has the floor (${Math.ceil(snap.claim.remainingMs / 1000)}s)!`,
          ),
        );
      } else if (!meForfeited) {
        const buzzBtn = el("button", { type: "button", class: "btn btn-primary" }, "Buzz / Claim Turn");
        buzzBtn.addEventListener("click", () => this.wsClient.claimTurn(snap.roundId));
        arena.appendChild(buzzBtn);
      }
    }

    if (canEditReducer && snap.myReducer) {
      const wb = el("div", { class: "workbench" });
      const tilesGrid = el("div", { class: "tiles-grid" });
      for (const tile of snap.myReducer.tiles) {
        const btn = el(
          "button",
          {
            type: "button",
            class: `tile-btn${tile.isDerived ? " is-derived" : ""}${
              this.wsSelectedTileId === tile.id ? " is-selected" : ""
            }`,
          },
          el("span", undefined, tile.display),
          tile.isDerived ? el("span", { class: "tile-expr" }, tile.expr) : null,
        );
        btn.addEventListener("click", () => this.handleWsTileTap(tile.id));
        tilesGrid.appendChild(btn);
      }
      wb.appendChild(tilesGrid);

      const opsRow = el("div", { class: "ops-row" });
      for (const op of ["add", "sub", "mul", "div"] as const) {
        const opBtn = el(
          "button",
          {
            type: "button",
            class: "op-btn",
            "aria-pressed": this.wsSelectedOp === op ? "true" : "false",
            "aria-label": op,
          },
          opSymbol(op),
        );
        opBtn.addEventListener("click", () => {
          this.wsSelectedOp = this.wsSelectedOp === op ? null : op;
          this.renderStage();
        });
        opsRow.appendChild(opBtn);
      }
      wb.appendChild(opsRow);

      const undoBtn = el(
        "button",
        { type: "button", class: "btn", disabled: !snap.myReducer.canUndo },
        "Undo",
      );
      undoBtn.addEventListener("click", () =>
        this.wsClient.undoStep({
          roundId: snap.roundId,
          ...(snap.claim ? { claimId: snap.claim.claimId } : {}),
          expectedRevision: snap.myReducer!.revision,
        }),
      );
      const resetBtn = el("button", { type: "button", class: "btn" }, "Reset");
      resetBtn.addEventListener("click", () =>
        this.wsClient.resetReducer({
          roundId: snap.roundId,
          ...(snap.claim ? { claimId: snap.claim.claimId } : {}),
          expectedRevision: snap.myReducer!.revision,
        }),
      );
      const ctrlRow = el("div", { class: "controls-row" }, undoBtn, resetBtn);
      if (!snap.guaranteedSolvable) {
        const noSol = el("button", { type: "button", class: "btn btn-danger" }, "No Solution");
        noSol.addEventListener("click", () => this.wsClient.claimNoSolution(snap.roundId));
        ctrlRow.appendChild(noSol);
      }
      wb.appendChild(ctrlRow);

      const exprInput = el("input", {
        type: "text",
        class: "text-input",
        maxlength: "128",
        placeholder: "Or type expression e.g. 8/(3-8/3)",
        "aria-label": "Room solution expression",
      }) as HTMLInputElement;
      const exprSubmit = el("button", { type: "submit", class: "btn btn-primary" }, "Submit");
      const exprForm = el("form", { class: "expr-form" }, exprInput, exprSubmit);
      exprForm.addEventListener("submit", (e) => {
        e.preventDefault();
        this.wsClient.submitExpr({
          roundId: snap.roundId,
          ...(snap.claim ? { claimId: snap.claim.claimId } : {}),
          expr: exprInput.value,
        });
      });
      wb.appendChild(exprForm);
      arena.appendChild(wb);
    } else if (!snap.guaranteedSolvable && !meForfeited && !snap.claim) {
      const noSol = el("button", { type: "button", class: "btn btn-danger" }, "Claim No Solution (+2)");
      noSol.addEventListener("click", () => this.wsClient.claimNoSolution(snap.roundId));
      arena.appendChild(noSol);
    }

    this.mainStage.appendChild(arena);
  }

  private renderFriendsLobby(): void {
    const nickInput = el("input", {
      type: "text",
      id: "friends-nickname",
      class: "text-input",
      maxlength: "24",
      value: this.wsNickname,
      required: true,
    }) as HTMLInputElement;
    nickInput.addEventListener("input", () => {
      this.wsNickname = nickInput.value;
      saveNickname(nickInput.value);
    });

    const createDeck = el(
      "select",
      { id: "create-deck", class: "select-input" },
      el("option", { value: "classic_1_9", selected: this.wsCreateDeck === "classic_1_9" }, "Classic 1–9"),
      el("option", { value: "playing_cards_a10", selected: this.wsCreateDeck === "playing_cards_a10" }, "Playing Cards A–10"),
      el("option", { value: "playing_cards_ak", selected: this.wsCreateDeck === "playing_cards_ak" }, "Playing Cards A–K"),
    ) as HTMLSelectElement;

    const createMode = el(
      "select",
      { id: "create-mode", class: "select-input" },
      el("option", { value: "claim_lock", selected: this.wsCreateMode === "claim_lock" }, "Tournament Claim & Lock"),
      el("option", { value: "simultaneous", selected: this.wsCreateMode === "simultaneous" }, "Simultaneous Speed Race"),
    ) as HTMLSelectElement;

    const createTarget = el(
      "select",
      { id: "create-target", class: "select-input" },
      el("option", { value: "5", selected: this.wsCreateTarget === 5 }, "First to 5"),
      el("option", { value: "10", selected: this.wsCreateTarget === 10 }, "First to 10"),
    ) as HTMLSelectElement;

    const createBtn = el("button", { type: "submit", class: "btn btn-primary" }, "Create Room");
    const createForm = el(
      "form",
      { class: "form-stack" },
      el("h2", { class: "modal-title" }, "Host a Room"),
      el("div", { class: "form-row" }, el("label", { for: "create-deck" }, "Deck"), createDeck),
      el("div", { class: "form-row" }, el("label", { for: "create-mode" }, "Turn Rule"), createMode),
      el("div", { class: "form-row" }, el("label", { for: "create-target" }, "Target Score"), createTarget),
      createBtn,
    );
    createForm.addEventListener("submit", (e) => {
      e.preventDefault();
      this.wsCreateDeck = createDeck.value as DeckType;
      this.wsCreateMode = createMode.value as RoomMode;
      this.wsCreateTarget = Number(createTarget.value);
      this.wsClient.createRoom({
        nickname: this.wsNickname.trim() || "Player",
        deckType: this.wsCreateDeck,
        mode: this.wsCreateMode,
        targetScore: this.wsCreateTarget,
        guaranteedSolvable: this.wsCreateGuaranteed,
      });
    });

    const codeInput = el("input", {
      type: "text",
      id: "join-code",
      class: "text-input",
      maxlength: "6",
      placeholder: "6-char Room Code",
      value: this.wsJoinCode,
      required: true,
    }) as HTMLInputElement;
    const secretInput = el("input", {
      type: "password",
      id: "join-secret",
      class: "text-input",
      maxlength: "64",
      placeholder: "Invite Secret",
      value: this.wsJoinSecret,
      required: true,
    }) as HTMLInputElement;
    const joinBtn = el("button", { type: "submit", class: "btn btn-primary" }, "Join Room");
    const joinForm = el(
      "form",
      { class: "form-stack" },
      el("h2", { class: "modal-title" }, "Join a Room"),
      el("div", { class: "form-row" }, el("label", { for: "join-code" }, "Room Code"), codeInput),
      el("div", { class: "form-row" }, el("label", { for: "join-secret" }, "Invite Secret"), secretInput),
      joinBtn,
    );
    joinForm.addEventListener("submit", (e) => {
      e.preventDefault();
      this.wsJoinCode = codeInput.value;
      this.wsJoinSecret = secretInput.value;
      this.wsClient.joinRoom({
        roomCode: this.wsJoinCode,
        inviteSecret: this.wsJoinSecret,
        nickname: this.wsNickname.trim() || "Player",
      });
    });

    this.mainStage.append(
      el(
        "div",
        { class: "panel form-row" },
        el("label", { for: "friends-nickname" }, "Your Nickname (max 24 chars)"),
        nickInput,
      ),
      el(
        "div",
        { class: "friends-grid" },
        el("div", { class: "panel" }, createForm),
        el("div", { class: "panel" }, joinForm),
      ),
    );
  }
}

const appRoot = document.getElementById("app");
if (appRoot) {
  const app = new Better24App(appRoot);
  app.init().catch((err) => {
    appRoot.textContent = `Better24 failed to initialize: ${String(err)}`;
  });
}
