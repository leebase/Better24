import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";

const REQUIRED_PALETTE_KEYS = [
  "cardBg",
  "cardBorder",
  "inkPrimary",
  "inkRedAccent",
  "inkMuted",
  "pipColor",
  "tableBg",
  "tableAccent",
  "tileBg",
  "tileSelectedBg",
  "tileDerivedBg",
];

/**
 * Validates the shared NanoBanana 3 deck manifest and verifies that every referenced
 * deck face, deck back, and app icon asset exists on disk.
 */
export function validateDeckAssets(assetsRoot) {
  const decksDir = path.join(assetsRoot, "decks");
  const manifestPath = path.join(decksDir, "manifest.json");
  if (!fs.existsSync(manifestPath)) {
    throw new Error(`Missing deck manifest: ${manifestPath}`);
  }
  const manifest = JSON.parse(fs.readFileSync(manifestPath, "utf8"));
  if (!manifest || manifest.schemaVersion !== 1) {
    throw new Error(`Unsupported deck manifest schemaVersion: ${manifest?.schemaVersion}`);
  }
  if (typeof manifest.defaultDeckId !== "string" || manifest.defaultDeckId.length === 0) {
    throw new Error("Manifest missing defaultDeckId");
  }
  if (!Array.isArray(manifest.decks) || manifest.decks.length === 0) {
    throw new Error("Manifest decks must be a non-empty array");
  }
  const seenIds = new Set();
  for (const deck of manifest.decks) {
    if (!deck || typeof deck.id !== "string" || !/^[a-z0-9-]+$/.test(deck.id)) {
      throw new Error(`Invalid deck id: ${String(deck?.id)}`);
    }
    if (seenIds.has(deck.id)) {
      throw new Error(`Duplicate deck id: ${deck.id}`);
    }
    seenIds.add(deck.id);
    if (typeof deck.faceImage !== "string" || typeof deck.backImage !== "string") {
      throw new Error(`Deck ${deck.id} missing faceImage/backImage`);
    }
    const facePath = path.resolve(decksDir, deck.faceImage);
    const backPath = path.resolve(decksDir, deck.backImage);
    if (!facePath.startsWith(decksDir + path.sep) || !backPath.startsWith(decksDir + path.sep)) {
      throw new Error(`Deck ${deck.id} asset path escapes decks directory`);
    }
    if (!fs.existsSync(facePath) || fs.statSync(facePath).size === 0) {
      throw new Error(`Missing or empty deck face image: ${facePath}`);
    }
    if (!fs.existsSync(backPath) || fs.statSync(backPath).size === 0) {
      throw new Error(`Missing or empty deck back image: ${backPath}`);
    }
    if (!deck.palette || typeof deck.palette !== "object") {
      throw new Error(`Deck ${deck.id} missing palette`);
    }
    for (const key of REQUIRED_PALETTE_KEYS) {
      if (typeof deck.palette[key] !== "string" || !/^#[0-9A-Fa-f]{6}$/.test(deck.palette[key])) {
        throw new Error(`Deck ${deck.id} invalid palette.${key}`);
      }
    }
  }
  if (!seenIds.has(manifest.defaultDeckId)) {
    throw new Error(`defaultDeckId "${manifest.defaultDeckId}" not found in decks`);
  }
  const iconPath = path.join(assetsRoot, "icon", "app-icon-1024.png");
  if (!fs.existsSync(iconPath) || fs.statSync(iconPath).size === 0) {
    throw new Error(`Missing app icon: ${iconPath}`);
  }
  return manifest;
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  const repoRoot = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..");
  const assetsRoot = path.join(repoRoot, "assets");
  const manifest = validateDeckAssets(assetsRoot);
  console.log(
    `Deck assets verified: ${manifest.decks.length} themes (${manifest.decks.map((d) => d.id).join(", ")}), default=${manifest.defaultDeckId}`,
  );
}
