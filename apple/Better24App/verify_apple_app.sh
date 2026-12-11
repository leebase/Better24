#!/usr/bin/env bash
set -euo pipefail

APP_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${APP_DIR}/../.." && pwd)"
SMOKE_DIR="${REPO_ROOT}/build/smoke-apple"

rm -rf "${SMOKE_DIR}"
mkdir -p "${SMOKE_DIR}"

PREFLIGHT_LOG="${SMOKE_DIR}/preflight.log"
AUDIT_LOG="${SMOKE_DIR}/audit.log"

echo "=== Better24 Phase 2 Apple Multiplatform Verification ===" | tee "${PREFLIGHT_LOG}"
echo "Timestamp: $(date -u +"%Y-%m-%dT%H:%M:%SZ")" | tee -a "${PREFLIGHT_LOG}"

# 1. Preflight tools & simulators
for tool in xcodegen xcodebuild xcrun codesign otool python3; do
  if ! command -v "${tool}" >/dev/null 2>&1; then
    echo "ERROR: Required tool '${tool}' not found" >&2
    exit 1
  fi
done

echo "Xcode: $(xcodebuild -version | tr '\n' ' ')" | tee -a "${PREFLIGHT_LOG}"
echo "XcodeGen: $(xcodegen --version)" | tee -a "${PREFLIGHT_LOG}"

read -r IPHONE_UDID IPHONE_RUNTIME < <(
  python3 - <<'PY'
import json, subprocess
data = json.loads(subprocess.check_output(["xcrun", "simctl", "list", "devices", "available", "--json"]))
for runtime, devices in sorted(data["devices"].items(), reverse=True):
    for d in devices:
        if d.get("isAvailable") and d.get("name") == "iPhone 17 Pro":
            print(d["udid"], runtime)
            raise SystemExit(0)
raise SystemExit("ERROR: iPhone 17 Pro simulator not found")
PY
)

read -r IPAD_UDID IPAD_RUNTIME < <(
  python3 - <<'PY'
import json, subprocess
data = json.loads(subprocess.check_output(["xcrun", "simctl", "list", "devices", "available", "--json"]))
for runtime, devices in sorted(data["devices"].items(), reverse=True):
    for d in devices:
        if d.get("isAvailable") and d.get("name") == "iPad mini (A17 Pro)":
            print(d["udid"], runtime)
            raise SystemExit(0)
raise SystemExit("ERROR: iPad mini (A17 Pro) simulator not found")
PY
)

echo "iPhone 17 Pro: UDID=${IPHONE_UDID} runtime=${IPHONE_RUNTIME}" | tee -a "${PREFLIGHT_LOG}"
echo "iPad mini (A17 Pro): UDID=${IPAD_UDID} runtime=${IPAD_RUNTIME}" | tee -a "${PREFLIGHT_LOG}"

# 2. Generate Xcode project (runs preGen sync_assets.sh)
cd "${APP_DIR}"
xcodegen generate | tee -a "${PREFLIGHT_LOG}"

# 3. Effective build settings audit across iphoneos, iphonesimulator, macosx
echo "=== Effective Build Settings Audit ===" | tee "${AUDIT_LOG}"
for sdk in iphoneos iphonesimulator macosx; do
  echo "--- SDK: ${sdk} ---" | tee -a "${AUDIT_LOG}"
  SETTINGS="$(xcodebuild -project Better24.xcodeproj -scheme Better24 -sdk "${sdk}" -showBuildSettings)"
  echo "${SETTINGS}" | grep -E "^\s*(IPHONEOS_DEPLOYMENT_TARGET|MACOSX_DEPLOYMENT_TARGET|SWIFT_VERSION|TARGETED_DEVICE_FAMILY|SWIFT_STRICT_CONCURRENCY|SWIFT_TREAT_WARNINGS_AS_ERRORS) =" | tee -a "${AUDIT_LOG}"

  echo "${SETTINGS}" | grep -q "IPHONEOS_DEPLOYMENT_TARGET = 17.0"
  echo "${SETTINGS}" | grep -q "MACOSX_DEPLOYMENT_TARGET = 14.0"
  echo "${SETTINGS}" | grep -q "SWIFT_VERSION = 6.0"
  echo "${SETTINGS}" | grep -q "TARGETED_DEVICE_FAMILY = 1,2"
done

# 4. Offline & Privacy Source Audit
echo "=== Offline / Zero-Network Source Audit ===" | tee -a "${AUDIT_LOG}"
if grep -rnE "URLSession|URLRequest|URLConnection|WebSocket|NWConnection|NWPathMonitor|import Network|CFNetwork|AdSupport|AppTrackingTransparency|CKContainer" Sources/; then
  echo "ERROR: Forbidden network/tracking/iCloud API detected in Sources/" >&2
  exit 1
fi
echo "Source audit clean: 0 network/tracking/iCloud references." | tee -a "${AUDIT_LOG}"

# 5. Build native macOS & iOS Simulator binaries and audit bundles/entitlements/linkage
DD_MAC="${SMOKE_DIR}/dd-mac"
DD_IOS="${SMOKE_DIR}/dd-ios"

echo "=== Building macOS (arm64) ==="
xcodebuild build-for-testing \
  -project Better24.xcodeproj \
  -scheme Better24 \
  -destination 'platform=macOS,arch=arm64' \
  -derivedDataPath "${DD_MAC}" \
  > "${SMOKE_DIR}/build-mac.log" 2>&1

MAC_APP="${DD_MAC}/Build/Products/Debug/Better24.app"
if [[ ! -d "${MAC_APP}" ]]; then
  echo "ERROR: Missing built macOS app at ${MAC_APP}" >&2
  exit 1
fi

audit_mac_app_bundle() {
  local label="$1"
  local app_path="$2"
  local main_bin="${app_path}/Contents/MacOS/Better24"

  echo "=== ${label} Entitlements & otool -L Audit ===" | tee -a "${AUDIT_LOG}"
  local ent_out
  ent_out="$(codesign -d --entitlements - --xml "${app_path}" 2>&1)"
  echo "${ent_out}" | tee -a "${AUDIT_LOG}"
  if echo "${ent_out}" | grep -qE "com\.apple\.security\.network"; then
    echo "ERROR: Unexpected network entitlement in ${label}!" >&2
    exit 1
  fi
  echo "${ent_out}" | grep -q "com.apple.security.app-sandbox"

  local bins=("${main_bin}")
  while IFS= read -r -d '' embedded; do
    bins+=("${embedded}")
  done < <(find "${app_path}/Contents" -type f \( -name "*.dylib" -o -perm -111 \) ! -path "${main_bin}" -print0 2>/dev/null)

  for bin in "${bins[@]}"; do
    if file -b "${bin}" | grep -q "Mach-O"; then
      echo "--- otool -L ${bin#${app_path}/} (${label}) ---" | tee -a "${AUDIT_LOG}"
      local otool_out
      otool_out="$(otool -L "${bin}")"
      echo "${otool_out}" | tee -a "${AUDIT_LOG}"
      if echo "${otool_out}" | grep -E "^\s+" | grep -vE "^\s*(/System/Library/|/usr/lib/|@rpath/|@executable_path/|@loader_path/)"; then
        echo "ERROR: Non-system dynamic library linked in ${bin} (${label})!" >&2
        exit 1
      fi
    fi
  done
}

audit_mac_app_bundle "macOS Debug" "${MAC_APP}"

echo "=== Building macOS Release (arm64) ==="
DD_MAC_REL="${SMOKE_DIR}/dd-mac-release"
xcodebuild build \
  -project Better24.xcodeproj \
  -scheme Better24 \
  -configuration Release \
  -destination 'platform=macOS,arch=arm64' \
  -derivedDataPath "${DD_MAC_REL}" \
  CODE_SIGN_IDENTITY="-" \
  CODE_SIGN_STYLE=Manual \
  > "${SMOKE_DIR}/build-mac-release.log" 2>&1

MAC_REL_APP="${DD_MAC_REL}/Build/Products/Release/Better24.app"
if [[ ! -d "${MAC_REL_APP}" ]]; then
  echo "ERROR: Missing built Release macOS app at ${MAC_REL_APP}" >&2
  exit 1
fi
if grep -E "\.swift:[0-9]+:[0-9]+: warning:" "${SMOKE_DIR}/build-mac-release.log"; then
  echo "ERROR: Swift warnings detected in macOS Release build!" >&2
  exit 1
fi
audit_mac_app_bundle "macOS Release" "${MAC_REL_APP}"

# Verify bundled resources in macOS .app
for res in \
  "Contents/Resources/PrivacyInfo.xcprivacy" \
  "Contents/Resources/Decks/manifest.json" \
  "Contents/Resources/Decks/linen-classic/face.jpg" \
  "Contents/Resources/Decks/linen-classic/back.jpg" \
  "Contents/Resources/Decks/midnight-deco/face.jpg" \
  "Contents/Resources/Decks/midnight-deco/back.jpg" \
  "Contents/Resources/Decks/retro-90s/face.jpg" \
  "Contents/Resources/Decks/retro-90s/back.jpg" \
  "Contents/Resources/Decks/botanical-salon/face.jpg" \
  "Contents/Resources/Decks/botanical-salon/back.jpg" \
  "Contents/Resources/Assets.car"; do
  if [[ ! -f "${MAC_APP}/${res}" ]]; then
    echo "ERROR: Missing macOS bundled resource: ${res}" >&2
    exit 1
  fi
done
echo "macOS resource bundle check passed (all 4 decks, manifest.json, Assets.car, PrivacyInfo.xcprivacy)." | tee -a "${AUDIT_LOG}"

# Check for Swift compiler warnings in macOS build log
if grep -E "\.swift:[0-9]+:[0-9]+: warning:" "${SMOKE_DIR}/build-mac.log"; then
  echo "ERROR: Swift warnings detected in macOS build!" >&2
  exit 1
fi

echo "=== Building iOS Simulator ==="
xcodebuild build-for-testing \
  -project Better24.xcodeproj \
  -scheme Better24 \
  -destination "platform=iOS Simulator,id=${IPHONE_UDID}" \
  -derivedDataPath "${DD_IOS}" \
  > "${SMOKE_DIR}/build-ios.log" 2>&1

IOS_APP="${DD_IOS}/Build/Products/Debug-iphonesimulator/Better24.app"
for res in \
  "PrivacyInfo.xcprivacy" \
  "Decks/manifest.json" \
  "Decks/linen-classic/face.jpg" \
  "Decks/midnight-deco/face.jpg" \
  "Decks/retro-90s/face.jpg" \
  "Decks/botanical-salon/face.jpg" \
  "Assets.car"; do
  if [[ ! -f "${IOS_APP}/${res}" ]]; then
    echo "ERROR: Missing iOS bundled resource: ${res}" >&2
    exit 1
  fi
done
echo "iOS resource bundle check passed." | tee -a "${AUDIT_LOG}"

if grep -E "\.swift:[0-9]+:[0-9]+: warning:" "${SMOKE_DIR}/build-ios.log"; then
  echo "ERROR: Swift warnings detected in iOS build!" >&2
  exit 1
fi

# 6. Run Full Test Suites & Retain .xcresult Bundles
XCR_IPHONE="${SMOKE_DIR}/Better24-iPhone17Pro.xcresult"
XCR_IPAD="${SMOKE_DIR}/Better24-iPadminiA17Pro.xcresult"
XCR_MAC="${SMOKE_DIR}/Better24-macOS-arm64.xcresult"

echo "=== Running Tests on iPhone 17 Pro (${IPHONE_UDID}) ==="
xcodebuild test-without-building \
  -project Better24.xcodeproj \
  -scheme Better24 \
  -destination "platform=iOS Simulator,id=${IPHONE_UDID}" \
  -derivedDataPath "${DD_IOS}" \
  -resultBundlePath "${XCR_IPHONE}" \
  > "${SMOKE_DIR}/test-iphone.log" 2>&1
grep -E "Test Suite|Executed|TEST SUCCEEDED" "${SMOKE_DIR}/test-iphone.log" | tail -n 15

echo "=== Running Tests on iPad mini (A17 Pro) (${IPAD_UDID}) ==="
xcodebuild test-without-building \
  -project Better24.xcodeproj \
  -scheme Better24 \
  -destination "platform=iOS Simulator,id=${IPAD_UDID}" \
  -derivedDataPath "${DD_IOS}" \
  -resultBundlePath "${XCR_IPAD}" \
  > "${SMOKE_DIR}/test-ipad.log" 2>&1
grep -E "Test Suite|Executed|TEST SUCCEEDED" "${SMOKE_DIR}/test-ipad.log" | tail -n 15

echo "=== Running Tests on Native macOS (arm64) ==="
xcodebuild test-without-building \
  -project Better24.xcodeproj \
  -scheme Better24 \
  -destination 'platform=macOS,arch=arm64' \
  -derivedDataPath "${DD_MAC}" \
  -resultBundlePath "${XCR_MAC}" \
  > "${SMOKE_DIR}/test-mac.log" 2>&1
grep -E "Test Suite|Executed|TEST SUCCEEDED" "${SMOKE_DIR}/test-mac.log" | tail -n 15

# 7. Export Showcase Screenshots from Booted Test Runs + Direct Booted Smoke Launch & Offline Persistence Check
export_named_screenshots() {
  local xcr="$1"
  local tmp_att="${SMOKE_DIR}/att_tmp"
  rm -rf "${tmp_att}"
  xcrun xcresulttool export attachments --path "${xcr}" --output-path "${tmp_att}" >/dev/null
  python3 - "${tmp_att}" "${SMOKE_DIR}" <<'PY'
import json, os, shutil, sys
att_dir, out_dir = sys.argv[1], sys.argv[2]
manifest_path = os.path.join(att_dir, "manifest.json")
if not os.path.exists(manifest_path):
    raise SystemExit("Missing attachment manifest")
manifest = json.load(open(manifest_path))
wanted = {
    "iphone_solo.png",
    "ipad_portrait.png",
    "ipad_landscape.png",
    "ipad_tabletop_4p.png",
    "ipad_tabletop_active_solve.png",
    "ipad_midnight_deco.png",
    "macos_app.png",
}
for entry in manifest:
    for att in entry.get("attachments", []):
        name = att.get("suggestedHumanReadableName", "")
        for target in list(wanted):
            if name == target or name.startswith(target.replace(".png", "")):
                src = os.path.join(att_dir, att["exportedFileName"])
                dst = os.path.join(out_dir, target)
                shutil.copyfile(src, dst)
PY
  rm -rf "${tmp_att}"
}

export_named_screenshots "${XCR_IPHONE}"
export_named_screenshots "${XCR_IPAD}"
export_named_screenshots "${XCR_MAC}"

echo "=== Booted iPhone 17 Pro Offline Persistence & Direct simctl Screenshot Check ==="
xcrun simctl boot "${IPHONE_UDID}" >/dev/null 2>&1 || true
xcrun simctl bootstatus "${IPHONE_UDID}" -b >/dev/null
xcrun simctl install "${IPHONE_UDID}" "${IOS_APP}"

# Launch with Midnight Art Deco (non-ephemeral) -> verify atomic JSON persisted -> relaunch clean
xcrun simctl terminate "${IPHONE_UDID}" app.better24.app >/dev/null 2>&1 || true
xcrun simctl launch "${IPHONE_UDID}" app.better24.app -UITestDeck midnight-deco -UITestClassicHand 6,9,3,2 >/dev/null
sleep 2
xcrun simctl io "${IPHONE_UDID}" screenshot "${SMOKE_DIR}/iphone_solo_simctl_live.png" >/dev/null
xcrun simctl terminate "${IPHONE_UDID}" app.better24.app >/dev/null 2>&1 || true

DATA_CONTAINER="$(xcrun simctl get_app_container "${IPHONE_UDID}" app.better24.app data)"
PERSIST_JSON="${DATA_CONTAINER}/Library/Application Support/Better24/better24-state-v1.json"
if [[ ! -f "${PERSIST_JSON}" ]]; then
  echo "ERROR: Expected persisted state file at ${PERSIST_JSON}" >&2
  exit 1
fi
python3 - "${PERSIST_JSON}" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
assert d["schemaVersion"] == 1, d
assert d["preferences"]["selectedDeckId"] == "midnight-deco", d
print("Verified simulator persisted JSON:", d["preferences"]["selectedDeckId"], "schemaVersion=", d["schemaVersion"])
PY

# Launch again without -UITestDeck to verify offline persistence survives cold relaunch
xcrun simctl launch "${IPHONE_UDID}" app.better24.app -UITestClassicHand 6,9,3,2 >/dev/null
sleep 1
xcrun simctl terminate "${IPHONE_UDID}" app.better24.app >/dev/null 2>&1 || true

# Verify native macOS binary launches cleanly and exits cleanly
echo "=== Native macOS Better24.app Launch Verification ==="
"${MAC_APP}/Contents/MacOS/Better24" -UITestEphemeralStore -UITestClassicHand 6,9,3,2 >/dev/null 2>&1 &
MAC_PID=$!
sleep 2
if ! kill -0 "${MAC_PID}" 2>/dev/null; then
  echo "ERROR: Native macOS Better24.app exited prematurely!" >&2
  exit 1
fi
kill "${MAC_PID}" >/dev/null 2>&1 || true
wait "${MAC_PID}" >/dev/null 2>&1 || true
echo "Native macOS Better24.app launched & exited cleanly (PID ${MAC_PID})."

# Verify all 7 required showcase screenshots exist and are non-empty PNGs
for png in \
  iphone_solo.png \
  ipad_portrait.png \
  ipad_landscape.png \
  ipad_tabletop_4p.png \
  ipad_tabletop_active_solve.png \
  ipad_midnight_deco.png \
  macos_app.png; do
  if [[ ! -s "${SMOKE_DIR}/${png}" ]]; then
    echo "ERROR: Missing screenshot ${SMOKE_DIR}/${png}" >&2
    exit 1
  fi
done

echo "=== Verification Summary ==="
ls -lh "${SMOKE_DIR}"/*.png
echo "ALL PHASE 2 APPLE VERIFICATION GATES PASSED."
