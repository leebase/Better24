import { describe, it } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import os from "node:os";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { validateDeckAssets } from "../scripts/check-decks.mjs";
import { resolveDeckTheme } from "../src/decks.ts";
import {
  applyStep,
  createReducerState,
  dealClassicDeck,
  simulateBotDecision,
  solveHand,
  verifyExpression,
} from "../../packages/engine/src/index.ts";

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..");
const ASSETS_ROOT = path.join(REPO_ROOT, "assets");

describe("Shared Deck Contract P1-A8", () => {
  it("validates all 4 NanoBanana 3 decks and app icon in assets/", () => {
    const manifest = validateDeckAssets(ASSETS_ROOT);
    assert.equal(manifest.schemaVersion, 1);
    assert.equal(manifest.defaultDeckId, "linen-classic");
    assert.deepEqual(
      manifest.decks.map((d) => d.id),
      ["linen-classic", "midnight-deco", "retro-90s", "botanical-salon"],
    );
  });

  it("falls back safely to defaultDeckId when saved theme ID is removed or unknown", () => {
    const manifest = validateDeckAssets(ASSETS_ROOT);
    assert.equal(resolveDeckTheme(manifest, "midnight-deco").id, "midnight-deco");
    assert.equal(resolveDeckTheme(manifest, "removed-theme").id, "linen-classic");
    assert.equal(resolveDeckTheme(manifest, null).id, "linen-classic");
    assert.equal(resolveDeckTheme(manifest, undefined).id, "linen-classic");
  });

  it("rejects missing referenced deck asset at build check time", () => {
    const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), "b24-decks-"));
    try {
      const decksDir = path.join(tmpDir, "decks");
      fs.mkdirSync(path.join(decksDir, "linen-classic"), { recursive: true });
      fs.mkdirSync(path.join(tmpDir, "icon"), { recursive: true });
      const orig = JSON.parse(
        fs.readFileSync(path.join(ASSETS_ROOT, "decks", "manifest.json"), "utf8"),
      );
      // Keep only linen-classic, omit back.jpg
      orig.decks = [orig.decks[0]];
      fs.writeFileSync(path.join(decksDir, "manifest.json"), JSON.stringify(orig));
      fs.writeFileSync(path.join(decksDir, "linen-classic", "face.jpg"), "dummy");
      fs.writeFileSync(path.join(tmpDir, "icon", "app-icon-1024.png"), "dummy");

      assert.throws(() => validateDeckAssets(tmpDir), /Missing or empty deck back image/);
    } finally {
      fs.rmSync(tmpDir, { recursive: true, force: true });
    }
  });

  it("adding or removing a presentation deck theme changes zero engine, scoring, or replay fixtures", () => {
    const manifest = validateDeckAssets(ASSETS_ROOT);
    const trimmedManifest = {
      ...manifest,
      decks: manifest.decks.filter((d) => d.id !== "botanical-salon"),
    };
    assert.equal(resolveDeckTheme(trimmedManifest, "botanical-salon").id, "linen-classic");

    // Engine fixtures remain 100% invariant regardless of presentation manifest
    const a1 = solveHand([3, 3, 8, 8]);
    const deal = dealClassicDeck("42", "all", 5);
    let r = createReducerState([3, 3, 8, 8]);
    r = applyStep(r, 2, "div", 0);
    r = applyStep(r, 1, "sub", 4);
    r = applyStep(r, 3, "div", 5);
    const ver = verifyExpression([3, 3, 8, 8], "8 / (3 - 8 / 3)");
    const bot = simulateBotDecision("17", [3, 3, 8, 8], "master");

    assert.equal(a1.difficultyDots, 3);
    assert.equal(a1.preferredSolution?.expr, "8 / (3 - 8 / 3)");
    assert.equal(deal.hands.length, 5);
    assert.equal(r.status, "solved");
    assert.equal(ver.equals24, true);
    assert.equal(typeof bot.willSolve, "boolean");
  });
});
