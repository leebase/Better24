import {
  type ClassicSlot,
  type DifficultyDots,
  type PlayingCard,
  type Suit,
} from "../../packages/engine/src/index.ts";
import { type DeckTheme } from "./decks.ts";
import { el, svgEl } from "./dom.ts";

export function renderDiamondPips(dots: DifficultyDots | null, labelPrefix = "Difficulty"): HTMLElement {
  const wrap = el("div", {
    class: "pip-badge",
    role: "img",
    "aria-label": dots ? `${labelPrefix}: ${dots} of 3` : `${labelPrefix} hidden`,
  });
  if (dots === null) {
    const q = el("span", { class: "pip-unknown" }, "?");
    wrap.appendChild(q);
    return wrap;
  }
  for (let i = 0; i < dots; i++) {
    const svg = svgEl(
      "svg",
      {
        class: "pip-diamond",
        viewBox: "0 0 24 24",
        width: "16",
        height: "16",
        "aria-hidden": "true",
      },
      svgEl("polygon", {
        points: "12,2 22,12 12,22 2,12",
        fill: "currentColor",
      }),
    );
    wrap.appendChild(svg);
  }
  return wrap;
}

function renderSuitSvg(suit: Suit, className = "suit-svg"): SVGSVGElement {
  let pathD: string;
  switch (suit) {
    case "spades":
      pathD =
        "M12 2C9 6 4 9.5 4 14a4.5 4.5 0 0 0 7.2 3.6L9.5 22h5l-1.7-4.4A4.5 4.5 0 0 0 20 14c0-4.5-5-8-8-12Z";
      break;
    case "hearts":
      pathD =
        "M12 21.35 10.55 20.03C5.4 15.36 2 12.28 2 8.5 2 5.42 4.42 3 7.5 3c1.74 0 3.41.81 4.5 2.09C13.09 3.81 14.76 3 16.5 3 19.58 3 22 5.42 22 8.5c0 3.78-3.4 6.86-8.55 11.54L12 21.35Z";
      break;
    case "diamonds":
      pathD = "M12 2 21 12 12 22 3 12Z";
      break;
    case "clubs":
      pathD =
        "M12 3a3.6 3.6 0 0 0-3.5 4.4A3.7 3.7 0 0 0 4 11a3.7 3.7 0 0 0 6.5 2.4L9 21h6l-1.5-7.6A3.7 3.7 0 0 0 20 11a3.7 3.7 0 0 0-4.5-3.6A3.6 3.6 0 0 0 12 3Z";
      break;
  }
  return svgEl(
    "svg",
    {
      class: className,
      viewBox: "0 0 24 24",
      "aria-hidden": "true",
    },
    svgEl("path", { d: pathD, fill: "currentColor" }),
  );
}

function formatPlayingCardRank(rank: number): string {
  if (rank === 1) return "A";
  if (rank === 11) return "J";
  if (rank === 12) return "Q";
  if (rank === 13) return "K";
  return String(rank);
}

function renderNumeralGlyph(value: number, sixNineUnderline: boolean): HTMLElement {
  const str = String(value);
  const needsUnderline = sixNineUnderline && (value === 6 || value === 9);
  return el(
    "span",
    {
      class: `card-numeral${needsUnderline ? " six-nine-underlined" : ""}`,
    },
    str,
  );
}

export function renderClassicSquareCard(
  slots: readonly ClassicSlot[],
  difficultyDots: DifficultyDots | null,
  deck: DeckTheme,
  sixNineUnderline: boolean,
): HTMLElement {
  const card = el("div", {
    class: "classic-card",
    role: "group",
    "aria-label": `Classic card ${slots.map((s) => s.value).join(", ")}`,
  });
  card.appendChild(
    el("img", {
      class: "card-face-bg",
      src: `/assets/decks/${deck.faceImage}`,
      alt: "",
    }),
  );

  // 4-quadrant positions: top, right, bottom, left (rotations 0, 90, 180, 270)
  const slotClasses = ["q-top", "q-right", "q-bottom", "q-left"];
  for (let i = 0; i < 4; i++) {
    const slot = slots[i]!;
    const cell = el(
      "div",
      {
        class: `classic-quadrant ${slotClasses[i]} rot-${slot.rotationDeg} ${
          slot.redHighlight ? "accent-red" : "accent-primary"
        }`,
      },
      renderNumeralGlyph(slot.value, sixNineUnderline),
    );
    card.appendChild(cell);
  }

  const centerPips = el("div", { class: "classic-center-pips" }, renderDiamondPips(difficultyDots));
  card.appendChild(centerPips);
  return card;
}

export function renderPlayingCardsRow(
  cards: readonly PlayingCard[],
  difficultyDots: DifficultyDots | null,
  deck: DeckTheme,
  sixNineUnderline: boolean,
): HTMLElement {
  const wrap = el("div", { class: "playing-hand-wrap" });
  const row = el("div", {
    class: "playing-cards-row",
    role: "group",
    "aria-label": `Playing cards ${cards.map((c) => `${formatPlayingCardRank(c.rank)} of ${c.suit}`).join(", ")}`,
  });

  for (const c of cards) {
    const isRed = c.suit === "hearts" || c.suit === "diamonds";
    const rankStr = formatPlayingCardRank(c.rank);
    const needsUnderline = sixNineUnderline && (c.rank === 6 || c.rank === 9);
    const cardEl = el(
      "div",
      {
        class: `playing-card ${isRed ? "accent-red" : "accent-primary"}`,
      },
      el("img", {
        class: "card-face-bg",
        src: `/assets/decks/${deck.faceImage}`,
        alt: "",
      }),
      el(
        "div",
        { class: "pc-corner pc-corner-tl" },
        el("span", { class: `pc-rank${needsUnderline ? " six-nine-underlined" : ""}` }, rankStr),
        renderSuitSvg(c.suit, "pc-corner-suit"),
      ),
      el(
        "div",
        { class: "pc-center" },
        renderSuitSvg(c.suit, "pc-center-suit"),
        c.rank === 1 || c.rank > 10
          ? el("span", { class: "pc-math-value" }, `=${c.rank}`)
          : null,
      ),
      el(
        "div",
        { class: "pc-corner pc-corner-br" },
        el("span", { class: `pc-rank${needsUnderline ? " six-nine-underlined" : ""}` }, rankStr),
        renderSuitSvg(c.suit, "pc-corner-suit"),
      ),
    );
    row.appendChild(cardEl);
  }

  const badgeRow = el(
    "div",
    { class: "playing-meta-row" },
    renderDiamondPips(difficultyDots),
  );
  wrap.appendChild(row);
  wrap.appendChild(badgeRow);
  return wrap;
}
