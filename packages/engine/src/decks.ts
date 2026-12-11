import { EngineError } from "./rational.ts";
import { SplitMix64 } from "./rng.ts";
import { type DifficultyDots, type HandAnalysis, solveHand } from "./solver.ts";

export type DeckType = "classic_1_9" | "playing_cards_a10" | "playing_cards_ak";
export type ClassicDifficultyFilter = "all" | DifficultyDots;
export type Suit = "spades" | "hearts" | "diamonds" | "clubs";

const SUITS: readonly Suit[] = ["spades", "hearts", "diamonds", "clubs"];
const CLASSIC_ROTATIONS: readonly [0, 90, 180, 270] = [0, 90, 180, 270];

export interface ClassicSlot {
  readonly value: number;
  readonly redHighlight: boolean;
  readonly rotationDeg: 0 | 90 | 180 | 270;
}

export interface ClassicDealtHand {
  readonly hand: readonly [number, number, number, number];
  readonly handKey: string;
  readonly slots: readonly [ClassicSlot, ClassicSlot, ClassicSlot, ClassicSlot];
  readonly analysis: HandAnalysis;
}

export interface PlayingCard {
  readonly id: string;
  readonly rank: number;
  readonly suit: Suit;
}

export interface PlayingCardDealtHand {
  readonly cards: readonly [PlayingCard, PlayingCard, PlayingCard, PlayingCard];
  readonly hand: readonly [number, number, number, number];
  readonly handKey: string;
  readonly analysis: HandAnalysis;
}

export interface DeckDealResult<T> {
  readonly hands: readonly T[];
  readonly exhausted: boolean;
}

let cachedClassicCatalog: readonly HandAnalysis[] | null = null;

export function getAllClassic495Analyses(): readonly HandAnalysis[] {
  if (cachedClassicCatalog !== null) {
    return cachedClassicCatalog;
  }
  const results: HandAnalysis[] = [];
  for (let a = 1; a <= 9; a++) {
    for (let b = a; b <= 9; b++) {
      for (let c = b; c <= 9; c++) {
        for (let d = c; d <= 9; d++) {
          results.push(solveHand([a, b, c, d]));
        }
      }
    }
  }
  cachedClassicCatalog = results;
  return results;
}

export function dealClassicDeck(
  seed: bigint | number | string,
  difficultyFilter: ClassicDifficultyFilter = "all",
  limit?: number,
): DeckDealResult<ClassicDealtHand> {
  if (
    difficultyFilter !== "all" &&
    difficultyFilter !== 1 &&
    difficultyFilter !== 2 &&
    difficultyFilter !== 3
  ) {
    throw new EngineError("INVALID_ARGUMENT", "Invalid classic difficultyFilter");
  }
  if (limit !== undefined && (!Number.isInteger(limit) || limit < 0)) {
    throw new EngineError("INVALID_ARGUMENT", "limit must be non-negative integer");
  }

  const catalog = getAllClassic495Analyses();
  const filtered = catalog.filter(
    (entry) =>
      entry.solvable &&
      (difficultyFilter === "all" || entry.difficultyDots === difficultyFilter),
  );

  if (filtered.length === 0) {
    return { hands: [], exhausted: true };
  }

  const rng = new SplitMix64(seed);
  const shuffled = [...filtered];
  rng.shuffleInPlace(shuffled);

  const count = limit === undefined ? shuffled.length : Math.min(limit, shuffled.length);
  const hands: ClassicDealtHand[] = [];
  for (let i = 0; i < count; i++) {
    const analysis = shuffled[i]!;
    const h = analysis.hand;
    const slots: [ClassicSlot, ClassicSlot, ClassicSlot, ClassicSlot] = [
      { value: h[0], redHighlight: h[0] === 6 || h[0] === 9, rotationDeg: CLASSIC_ROTATIONS[0] },
      { value: h[1], redHighlight: h[1] === 6 || h[1] === 9, rotationDeg: CLASSIC_ROTATIONS[1] },
      { value: h[2], redHighlight: h[2] === 6 || h[2] === 9, rotationDeg: CLASSIC_ROTATIONS[2] },
      { value: h[3], redHighlight: h[3] === 6 || h[3] === 9, rotationDeg: CLASSIC_ROTATIONS[3] },
    ];
    hands.push({
      hand: h,
      handKey: analysis.handKey,
      slots,
      analysis,
    });
  }

  return {
    hands,
    exhausted: count >= shuffled.length,
  };
}

export function buildOrderedPlayingCardDeck(
  deckType: "playing_cards_a10" | "playing_cards_ak",
): PlayingCard[] {
  const maxRank = deckType === "playing_cards_a10" ? 10 : 13;
  const deck: PlayingCard[] = [];
  for (let rank = 1; rank <= maxRank; rank++) {
    for (const suit of SUITS) {
      deck.push({
        id: `${rank}_${suit}`,
        rank,
        suit,
      });
    }
  }
  return deck;
}

export function dealPlayingCardDeck(
  deckType: "playing_cards_a10" | "playing_cards_ak",
  seed: bigint | number | string,
  guaranteedSolvable: boolean,
  limit?: number,
): DeckDealResult<PlayingCardDealtHand> {
  if (deckType !== "playing_cards_a10" && deckType !== "playing_cards_ak") {
    throw new EngineError("INVALID_ARGUMENT", "Invalid playing card deckType");
  }
  if (limit !== undefined && (!Number.isInteger(limit) || limit < 0)) {
    throw new EngineError("INVALID_ARGUMENT", "limit must be non-negative integer");
  }

  const deck = buildOrderedPlayingCardDeck(deckType);
  const rng = new SplitMix64(seed);
  rng.shuffleInPlace(deck);

  const totalBlocks = deck.length / 4;
  const hands: PlayingCardDealtHand[] = [];
  let block = 0;

  while (block < totalBlocks) {
    if (limit !== undefined && hands.length >= limit) {
      break;
    }
    const base = block * 4;
    block++;
    const c0 = deck[base]!;
    const c1 = deck[base + 1]!;
    const c2 = deck[base + 2]!;
    const c3 = deck[base + 3]!;
    const hand: [number, number, number, number] = [c0.rank, c1.rank, c2.rank, c3.rank];
    const analysis = solveHand(hand);
    if (guaranteedSolvable && !analysis.solvable) {
      continue;
    }
    hands.push({
      cards: [c0, c1, c2, c3],
      hand,
      handKey: analysis.handKey,
      analysis,
    });
  }

  return {
    hands,
    exhausted: block >= totalBlocks,
  };
}
