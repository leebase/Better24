#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
APP_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
REPO_ROOT="$(cd "${APP_ROOT}/../.." && pwd)"

SRC_DECKS="${REPO_ROOT}/assets/decks"
SRC_MANIFEST="${SRC_DECKS}/manifest.json"
SRC_ICON="${REPO_ROOT}/assets/icon/app-icon-1024.png"

DST_RES="${APP_ROOT}/Resources"
DST_DECKS="${DST_RES}/Decks"
DST_XCASSETS="${DST_RES}/Assets.xcassets"

REQUIRED_DECKS=("linen-classic" "midnight-deco" "retro-90s" "botanical-salon")

echo "[sync_assets] Verifying source assets in ${REPO_ROOT}/assets..."

if [[ ! -f "${SRC_MANIFEST}" ]]; then
  echo "ERROR: Missing deck manifest at ${SRC_MANIFEST}" >&2
  exit 1
fi

if [[ ! -f "${SRC_ICON}" ]]; then
  echo "ERROR: Missing app icon at ${SRC_ICON}" >&2
  exit 1
fi

for deck in "${REQUIRED_DECKS[@]}"; do
  if [[ ! -f "${SRC_DECKS}/${deck}/face.jpg" ]]; then
    echo "ERROR: Missing face image for deck '${deck}' at ${SRC_DECKS}/${deck}/face.jpg" >&2
    exit 1
  fi
  if [[ ! -f "${SRC_DECKS}/${deck}/back.jpg" ]]; then
    echo "ERROR: Missing back image for deck '${deck}' at ${SRC_DECKS}/${deck}/back.jpg" >&2
    exit 1
  fi
done

mkdir -p "${DST_DECKS}" "${DST_XCASSETS}"

# Copy manifest and deck folders for direct bundle loading
cp -f "${SRC_MANIFEST}" "${DST_DECKS}/manifest.json"
for deck in "${REQUIRED_DECKS[@]}"; do
  mkdir -p "${DST_DECKS}/${deck}"
  cp -f "${SRC_DECKS}/${deck}/face.jpg" "${DST_DECKS}/${deck}/face.jpg"
  cp -f "${SRC_DECKS}/${deck}/back.jpg" "${DST_DECKS}/${deck}/back.jpg"
done

# Root Assets.xcassets Contents.json
cat > "${DST_XCASSETS}/Contents.json" <<'JSON'
{
  "info" : {
    "author" : "xcode",
    "version" : 1
  }
}
JSON

# AppIcon.appiconset (iOS + macOS sizes derived cleanly via sips from 1024px source)
APPICON_DIR="${DST_XCASSETS}/AppIcon.appiconset"
mkdir -p "${APPICON_DIR}"
cp -f "${SRC_ICON}" "${APPICON_DIR}/icon-1024.png"

sips -z 16 16 "${SRC_ICON}" --out "${APPICON_DIR}/icon-mac-16.png" >/dev/null
sips -z 32 32 "${SRC_ICON}" --out "${APPICON_DIR}/icon-mac-32.png" >/dev/null
sips -z 64 64 "${SRC_ICON}" --out "${APPICON_DIR}/icon-mac-64.png" >/dev/null
sips -z 128 128 "${SRC_ICON}" --out "${APPICON_DIR}/icon-mac-128.png" >/dev/null
sips -z 256 256 "${SRC_ICON}" --out "${APPICON_DIR}/icon-mac-256.png" >/dev/null
sips -z 512 512 "${SRC_ICON}" --out "${APPICON_DIR}/icon-mac-512.png" >/dev/null

cat > "${APPICON_DIR}/Contents.json" <<'JSON'
{
  "images" : [
    {
      "filename" : "icon-1024.png",
      "idiom" : "universal",
      "platform" : "ios",
      "size" : "1024x1024"
    },
    {
      "filename" : "icon-mac-16.png",
      "idiom" : "mac",
      "scale" : "1x",
      "size" : "16x16"
    },
    {
      "filename" : "icon-mac-32.png",
      "idiom" : "mac",
      "scale" : "2x",
      "size" : "16x16"
    },
    {
      "filename" : "icon-mac-32.png",
      "idiom" : "mac",
      "scale" : "1x",
      "size" : "32x32"
    },
    {
      "filename" : "icon-mac-64.png",
      "idiom" : "mac",
      "scale" : "2x",
      "size" : "32x32"
    },
    {
      "filename" : "icon-mac-128.png",
      "idiom" : "mac",
      "scale" : "1x",
      "size" : "128x128"
    },
    {
      "filename" : "icon-mac-256.png",
      "idiom" : "mac",
      "scale" : "2x",
      "size" : "128x128"
    },
    {
      "filename" : "icon-mac-256.png",
      "idiom" : "mac",
      "scale" : "1x",
      "size" : "256x256"
    },
    {
      "filename" : "icon-mac-512.png",
      "idiom" : "mac",
      "scale" : "2x",
      "size" : "256x256"
    },
    {
      "filename" : "icon-mac-512.png",
      "idiom" : "mac",
      "scale" : "1x",
      "size" : "512x512"
    },
    {
      "filename" : "icon-1024.png",
      "idiom" : "mac",
      "scale" : "2x",
      "size" : "512x512"
    }
  ],
  "info" : {
    "author" : "xcode",
    "version" : 1
  }
}
JSON

# Deck image sets in Assets.xcassets
for deck in "${REQUIRED_DECKS[@]}"; do
  for role in "face" "back"; do
    IMGSET_DIR="${DST_XCASSETS}/${deck}-${role}.imageset"
    mkdir -p "${IMGSET_DIR}"
    cp -f "${SRC_DECKS}/${deck}/${role}.jpg" "${IMGSET_DIR}/${deck}-${role}.jpg"
    cat > "${IMGSET_DIR}/Contents.json" <<JSON
{
  "images" : [
    {
      "filename" : "${deck}-${role}.jpg",
      "idiom" : "universal"
    }
  ],
  "info" : {
    "author" : "xcode",
    "version" : 1
  }
}
JSON
  done
done

echo "[sync_assets] Synced 4 decks, manifest.json, and AppIcon cleanly."
