export interface DeckPalette {
  readonly cardBg: string;
  readonly cardBorder: string;
  readonly inkPrimary: string;
  readonly inkRedAccent: string;
  readonly inkMuted: string;
  readonly pipColor: string;
  readonly tableBg: string;
  readonly tableAccent: string;
  readonly tileBg: string;
  readonly tileSelectedBg: string;
  readonly tileDerivedBg: string;
}

export interface DeckTheme {
  readonly id: string;
  readonly name: string;
  readonly tagline: string;
  readonly surfaceTone: "light" | "dark";
  readonly faceImage: string;
  readonly backImage: string;
  readonly palette: DeckPalette;
  readonly typography: {
    readonly style: "serif" | "geometric" | "monospace";
  };
}

export interface DeckManifest {
  readonly schemaVersion: 1;
  readonly license: string;
  readonly generator: string;
  readonly defaultDeckId: string;
  readonly accessibility: {
    readonly sixNineUnderline: boolean;
    readonly minNumeralContrastRatio: number;
    readonly minPipContrastRatio: number;
  };
  readonly decks: readonly DeckTheme[];
}

/**
 * Resolves a saved deck ID against the manifest, falling back safely to defaultDeckId
 * if the saved theme was removed or unknown.
 */
export function resolveDeckTheme(
  manifest: DeckManifest,
  savedDeckId: string | null | undefined,
): DeckTheme {
  if (typeof savedDeckId === "string") {
    const found = manifest.decks.find((d) => d.id === savedDeckId);
    if (found) return found;
  }
  const def = manifest.decks.find((d) => d.id === manifest.defaultDeckId);
  if (def) return def;
  return manifest.decks[0]!;
}

export function applyDeckCssVars(root: HTMLElement, deck: DeckTheme): void {
  const p = deck.palette;
  root.style.setProperty("--deck-card-bg", p.cardBg);
  root.style.setProperty("--deck-card-border", p.cardBorder);
  root.style.setProperty("--deck-ink-primary", p.inkPrimary);
  root.style.setProperty("--deck-ink-red", p.inkRedAccent);
  root.style.setProperty("--deck-ink-muted", p.inkMuted);
  root.style.setProperty("--deck-pip-color", p.pipColor);
  root.style.setProperty("--deck-table-bg", p.tableBg);
  root.style.setProperty("--deck-table-accent", p.tableAccent);
  root.style.setProperty("--deck-tile-bg", p.tileBg);
  root.style.setProperty("--deck-tile-selected", p.tileSelectedBg);
  root.style.setProperty("--deck-tile-derived", p.tileDerivedBg);
  root.dataset["deckTone"] = deck.surfaceTone;
  root.dataset["deckTypography"] = deck.typography.style;
}
