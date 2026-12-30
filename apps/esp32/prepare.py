"""Apply the KoboLogicPuzzles extension to the pinned CrossPoint checkout."""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
from upstream_pins import load_pins
from resource_compression import apply_resource_compression
from edge_gestures import apply_edge_gestures

HERE = Path(__file__).resolve().parent
UPSTREAM = load_pins()["crosspoint"]["commit"]

def replace(root, path, old, new):
    file = root / path
    text = file.read_text()
    if text.count(old) != 1:
        raise RuntimeError(f"Unexpected upstream context in {path}: {old[:80]!r}")
    file.write_text(text.replace(old, new, 1))

def apply_overlay(root):
    version = (HERE / "VERSION").read_text().strip()
    if not re.fullmatch(r"(?:0|[1-9][0-9]{0,3})(?:\.(?:0|[1-9][0-9]{0,3})){2}", version):
        raise ValueError("VERSION must be a plain three-part version")
    dest = root / "src/klp"
    shutil.copytree(HERE / "overlay", dest)
    (dest / "Version.h").write_text(f'#pragma once\nnamespace klp {{ inline constexpr char firmwareVersion[] = "{version}"; }}\n')

    p = "src/activities/ActivityManager.h"
    replace(root,p,"FILE_TRANSFER, SETTINGS_MENU","FILE_TRANSFER, LOGIC_PUZZLES, SETTINGS_MENU")
    p = "src/activities/home/HomeActivity.h"
    replace(root,p,"    if (item == HomeMenuItem::SETTINGS_MENU) return i;","    if (item == HomeMenuItem::LOGIC_PUZZLES) return i;\n    ++i;\n    if (item == HomeMenuItem::SETTINGS_MENU) return i;")
    replace(root,p,"    if (idx == i) return HomeMenuItem::SETTINGS_MENU;","    if (idx == i++) return HomeMenuItem::LOGIC_PUZZLES;\n    if (idx == i) return HomeMenuItem::SETTINGS_MENU;")
    p = "src/activities/home/HomeActivity.cpp"
    replace(root,p,'#include "fontIds.h"','#include "fontIds.h"\n#include "klp/LibraryActivity.h"')
    replace(root,p,"int count = 4;  // File Browser, Library, File transfer, Settings","int count = 5;  // File Browser, Library, File transfer, Logic Puzzles, Settings")
    replace(root,p,"      case HomeMenuItem::SETTINGS_MENU:","      case HomeMenuItem::LOGIC_PUZZLES:\n        activityManager.replaceActivity(std::make_unique<klp::LibraryActivity>(renderer, mappedInput));\n        break;\n      case HomeMenuItem::SETTINGS_MENU:")
    replace(root,p,'tr(STR_SETTINGS_TITLE)};','"Logic Puzzles", tr(STR_SETTINGS_TITLE)};')
    replace(root,p,"{Folder, Library, Transfer, Settings}","{Folder, Library, Transfer, Plugins, Settings}")
    p = "src/components/CoverGridHomeUi.h"
    replace(root,p,"std::array<freeink::ui::TabItem, 5>","std::array<freeink::ui::TabItem, 6>")
    p = "src/components/CoverGridHomeUi.cpp"
    replace(root,p,"TransferIcon, Settings2Icon","TransferIcon, nullptr, Settings2Icon")
    replace(root,p,"for (int i = 0; i < 5; ++i)","for (int i = 0; i < 6; ++i)")
    replace(root,p,"    const uint8_t* bitmap = icon == 2",'''    if (icon == 4) {
      const auto x = iconRect.x, y = iconRect.y, w = iconRect.width;
      self.renderer.drawRect(x+3,y+3,w-6,w-6);
      self.renderer.drawLine(x+w/2,y+3,x+w/2,y+w-4);
      self.renderer.drawLine(x+3,y+w/2,x+w-4,y+w/2);
      return true;
    }
    const uint8_t* bitmap = icon == 2''')
    # The reader's flick/tap classifier deliberately filters small movements.
    # Grid drawing needs the last physical contact sample even for short drags.
    p = "freeink-sdk/libs/hardware/InputManager/include/InputManager.h"
    replace(root,p,"  bool wasTouchReleased() const;",
            "  bool wasTouchReleased() const;\n  bool wasTouchReleasedAt(float& sx, float& sy, float& ex, float& ey) const;")
    p = "freeink-sdk/libs/hardware/InputManager/src/InputManager.cpp"
    replace(root,p,"void InputManager::normalizeTouchPoint(", """bool InputManager::wasTouchReleasedAt(float& sx, float& sy, float& ex, float& ey) const {
#if FREEINK_CAP_TOUCH
  if (!touchReleasedEvent || touchSuppressed || touchMultiContactSequence ||
      !touchDownPoint.valid || !touchUpPoint.valid) return false;
  normalizeTouchPoint(touchDownPoint.x, touchDownPoint.y, sx, sy);
  normalizeTouchPoint(touchUpPoint.x, touchUpPoint.y, ex, ey);
  return true;
#else
  (void)sx; (void)sy; (void)ex; (void)ey;
  return false;
#endif
}

void InputManager::normalizeTouchPoint(""")
    p = "lib/hal/HalGPIO.h"
    replace(root,p,"  bool wasTouchReleased() const;",
            "  bool wasTouchReleased() const;\n  bool wasTouchReleasedAt(float& sx, float& sy, float& ex, float& ey) const;")
    p = "lib/hal/HalGPIO.cpp"
    replace(root,p,"bool HalGPIO::isTouchTapCandidate(", """bool HalGPIO::wasTouchReleasedAt(float& sx, float& sy, float& ex, float& ey) const {
#ifdef CROSSPOINT_SERIAL_TEST_HOOKS
  if (tapPhase != 0) {
    if (tapPhase != 2) return false;
    sx = ex = tapNx;
    sy = ey = tapNy;
    return true;
  }
#endif
  return inputMgr.wasTouchReleasedAt(sx, sy, ex, ey);
}

bool HalGPIO::isTouchTapCandidate(""")
    p = "src/MappedInputManager.h"
    replace(root,p,"  bool wasScreenTouchReleased() const;",
            "  bool wasScreenTouchReleased() const;\n  bool wasScreenTouchReleasedAt(int& sx, int& sy, int& ex, int& ey) const;")
    p = "src/MappedInputManager.cpp"
    replace(root,p,"bool MappedInputManager::wasScreenTouchReleased() const { return gpio.wasTouchReleased(); }",
            """bool MappedInputManager::wasScreenTouchReleased() const { return gpio.wasTouchReleased(); }

bool MappedInputManager::wasScreenTouchReleasedAt(int& sx, int& sy, int& ex, int& ey) const {
  float nxs, nys, nxe, nye;
  if (!gpio.wasTouchReleasedAt(nxs, nys, nxe, nye)) return false;
  renderer.tapToLogical(nxs, nys, sx, sy);
  renderer.tapToLogical(nxe, nye, ex, ey);
  return true;
}""")
    # Let the puzzle renderer dither only a scaled glyph's ink in BW mode,
    # keeping existing grid/wall pixels and every default text caller intact.
    p = "lib/GfxRenderer/GfxRenderer.h"
    replace(root,p,"int scale256) const;\n  // Unscaled metrics for laying out drawScaledCodepoint",
            "int scale256, int inkDensity = 4) const;\n  // Unscaled metrics for laying out drawScaledCodepoint")
    p = "lib/GfxRenderer/GfxRenderer.cpp"
    replace(root,p,"const int baselineY, const int scale256) const {\n  if (scale256 <= 0) return 0;",
            "const int baselineY, const int scale256, const int inkDensity) const {\n  if (scale256 <= 0) return 0;")
    replace(root,p,"""        if (level == 0) continue;
        run[i >> 2] |= static_cast<uint8_t>(level << (6 - (i & 3) * 2));""",
            """        if (level == 0) continue;
        // In the monochrome puzzle view, skip selected ink pixels rather
        // than whitening the background of the glyph's bounding rectangle.
        if (mode == BW && inkDensity < 4 && ((left + runX + i + 2 * (top + dy)) & 3) >= inkDensity) continue;
        run[i >> 2] |= static_cast<uint8_t>(level << (6 - (i & 3) * 2));""")
    # Native reading sync must validate the server, just like KLP and OTA.
    p = "lib/KOReaderSync/KOReaderSyncClient.cpp"
    replace(root,p,'#include <SecureHttpClient.h>','#include <SecureHttpClient.h>\n#include "../../src/klp/ReadingSyncTls.h"')
    file = root / p
    source = file.read_text()
    old = "  http.setInsecure();"
    if source.count(old) != 4:
        raise RuntimeError("Unexpected native reading sync TLS call sites")
    file.write_text(source.replace(old, "  if (!klp::secureReadingSync(http, url)) return NETWORK_ERROR;"))
    p = "src/sync/SyncRequest.cpp"
    replace(root,p,'#include "SyncRequest.h"','#include "SyncRequest.h"\n#include "../klp/ReadingSyncTls.h"')
    replace(root,p,"  if (http) http->setInsecure();","")
    replace(root,p,"  if (!http->begin(url)) {","  if (!klp::secureReadingSync(*http, url) || !http->begin(url)) {")
    # Extend the activity-owned CrossPoint web server, rather than starting
    # another persistent background service. Protect the entire KLP store
    # from generic web, WebDAV and plugin file access (including FAT aliases).
    p = "src/network/ProtectedPaths.h"
    replace(root,p,'"/.crosspoint/koreader.json"};', '"/.crosspoint/koreader.json", "/.crosspoint/klp"};')
    p = "src/network/CrossPointWebServer.h"
    replace(root,p,"#include <WebSocketsServer.h>",'#include <WebSocketsServer.h>\n#include "klp/WebSession.h"')
    replace(root,p,"  bool isRunning() const { return running; }","""  bool isRunning() const { return running; }
  bool puzzleSettingsEnabled() const { return klpTransfer.enabled(); }
""")
    replace(root,p,"  bool running = false;","  klp::WebSession klpTransfer;\n  bool running = false;")
    p = "src/network/CrossPointWebServer.cpp"
    replace(root,p,'#include "ProtectedPaths.h"','#include "ProtectedPaths.h"\n#include "klp/KlpWebSettings.h"')
    replace(root,p,'        {"/settings", HTTP_GET,', '''        {"/klp", HTTP_GET, [](S& s) { klp::webSettingsPage(*s.server, s.klpTransfer); }, nullptr},
        {"/api/klp", HTTP_GET, [](S& s) { klp::webSettingsApi(*s.server, s.klpTransfer, false); }, nullptr},
        {"/api/klp", HTTP_POST, [](S& s) { klp::webSettingsApi(*s.server, s.klpTransfer, true); }, nullptr},
        {"/settings", HTTP_GET,''')
    replace(root,p,'                                    "Lock-Token", "Timeout",     "If-None-Match", "Host"};\n  server->collectHeaders(collectedHeaders, 8);',
            '                                    "Lock-Token", "Timeout",     "If-None-Match", "Host", "X-KLP-Request"};\n  server->collectHeaders(collectedHeaders, 9);')
    replace(root,p,"  server->begin();","  server->begin();\n  klpTransfer.begin();")
    replace(root,p,"  running = false;  // Set this FIRST to prevent handleClient from using server",
            "  running = false;  // Set this FIRST to prevent handleClient from using server\n  klpTransfer.stop();")
    replace(root,p,"  HalFile root = Storage.open(path);",
            "  if (protectedpaths::isSensitivePath(path)) return;\n  HalFile root = Storage.open(path);")
    replace(root,p,'  LOG_DBG("WEB", "Creating folder: %s", folderPath.c_str());','''  if (protectedpaths::isSensitivePath(folderPath.c_str())) {
    server->send(403, "text/plain", "Cannot access system files");
    return;
  }
  LOG_DBG("WEB", "Creating folder: %s", folderPath.c_str());''')
    p = "src/network/html/HomePage.html"
    replace(root,p,'    <div class="card">\n      <h2>Device Status</h2>','''    <div class="card">
      <h2>Logic Puzzles</h2>
      <a href="/klp">Puzzle server, filters and game options</a>
    </div>
    <div class="card">
      <h2>Device Status</h2>''')
    p = "src/network/html/SettingsPage.html"
    replace(root,p,'  <div id="settings-container">','  <div class="card"><a href="/klp">Logic Puzzles settings and filters</a></div>\n  <div id="settings-container">')
    p = "src/activities/network/NetworkModeSelectionActivity.h"
    replace(root,p,"USB_DRIVE, OPDS_BROWSER","USB_DRIVE, OPDS_BROWSER, FTP_BROWSER")
    replace(root,p,"  static constexpr int MAX_ITEM_COUNT = 5;","  static constexpr int MAX_ITEM_COUNT = 6;")
    replace(root,p,"  static constexpr int MAX_ITEM_COUNT = 4;","  static constexpr int MAX_ITEM_COUNT = 5;")
    p = "src/activities/network/NetworkModeSelectionActivity.cpp"
    replace(root,p,"    {NetworkMode::OPDS_BROWSER, StrId::STR_OPDS_BROWSER,", """    {NetworkMode::FTP_BROWSER, StrId::STR_OPDS_BROWSER, StrId::STR_OPDS_DESC, UIIcon::Book},
    {NetworkMode::OPDS_BROWSER, StrId::STR_OPDS_BROWSER,""")
    replace(root,p,"    item.label = I18N.get(row.label);\n    item.subtitle = I18N.get(row.desc);","""    if (row.mode == NetworkMode::FTP_BROWSER) {
      item.label = "FTP browser";
      item.subtitle = "Browse a remote FTP server and download books";
    } else {
      item.label = I18N.get(row.label);
      item.subtitle = I18N.get(row.desc);
    }""")
    p = "src/activities/network/CrossPointWebServerActivity.cpp"
    replace(root,p,'#include "CrossPointWebServerActivity.h"','#include "CrossPointWebServerActivity.h"\n#include "klp/FtpActivity.h"')
    replace(root,p,"  } else if (mode == NetworkMode::OPDS_BROWSER) {\n    modeName", "  } else if (mode == NetworkMode::FTP_BROWSER) {\n    modeName = \"FTP Browser\";\n  } else if (mode == NetworkMode::OPDS_BROWSER) {\n    modeName")
    replace(root,p,"  if (mode == NetworkMode::CONNECT_CALIBRE) {\n    startActivityForResult(\n        std::make_unique<CalibreConnectActivity>(renderer, mappedInput),", """  if (mode == NetworkMode::CONNECT_CALIBRE || mode == NetworkMode::FTP_BROWSER) {
    std::unique_ptr<Activity> transferActivity;
    if (mode == NetworkMode::FTP_BROWSER) transferActivity = std::make_unique<klp::FtpActivity>(renderer, mappedInput);
    else transferActivity = std::make_unique<CalibreConnectActivity>(renderer, mappedInput);
    startActivityForResult(
        std::move(transferActivity),""")
    replace(root,p,'  const auto labels = mappedInput.mapLabels(tr(STR_EXIT), "", "", "");','''  if (webServer) {
    const int bottom = renderer.getScreenHeight();
    if (!webServer->puzzleSettingsEnabled()) {
      renderer.drawCenteredText(SMALL_FONT_ID, bottom - 78, "Puzzle settings require trusted Wi-Fi.", true);
    } else {
      renderer.drawCenteredText(SMALL_FONT_ID, bottom - 78, "Puzzle settings: no password.", true);
      renderer.drawCenteredText(SMALL_FONT_ID, bottom - 56, "Trusted network only; HTTP is not encrypted.", true);
    }
  }
  const auto labels = mappedInput.mapLabels(tr(STR_EXIT), "", "", "");''')
    p = "src/activities/settings/OtaUpdateActivity.cpp"
    replace(root,p,'#include "fontIds.h"','#include "fontIds.h"\n#include "klp/Version.h"')
    replace(root,p,"+ CROSSPOINT_VERSION).c_str()","+ klp::firmwareVersion).c_str()")
    replace(root,p,"failedDetail = res == OtaUpdater::WRONG_DEVICE_ERROR ? tr(STR_FIRMWARE_WRONG_DEVICE) : nullptr;","failedDetail = res == OtaUpdater::LOW_BATTERY_ERROR ? \"Charge battery to at least 40%\" :\n          (res == OtaUpdater::WRONG_DEVICE_ERROR ? tr(STR_FIRMWARE_WRONG_DEVICE) : nullptr);")
    p = "src/activities/settings/AboutActivity.cpp"
    replace(root,p,'#include "MappedInputManager.h"','#include "MappedInputManager.h"\n#include "klp/Version.h"')
    replace(root,p,"rowValues_[ITEM_FIRMWARE] = CROSSPOINT_VERSION;","rowValues_[ITEM_FIRMWARE] = std::string(CROSSPOINT_VERSION) + \" / KLP \" + klp::firmwareVersion;")
    # SHA-384/SHA-512 are opt-in in Arduino-wolfSSL 5.7.2. The public
    # certificate chains used by Let's Encrypt and GitHub can use them even
    # if TLS negotiates a SHA-256 cipher suite (HASH_TYPE_E = -232).
    # Set flags globally so the application and every wolfCrypt translation
    # unit agree. This is separate from changing the trusted CA set.
    replace(root,"platformio.ini","  -DWOLFSSL_TLS13\n", """  -DWOLFSSL_TLS13
  -DWOLFSSL_SHA384
  -DWOLFSSL_SHA512
""")
    # The SDK's verified path must fail on a rejected root bundle or hostname
    # setup failure, not merely rely on its default verification settings.
    # Do not change unrelated upstream clients that explicitly opt out.
    p = "freeink-sdk/libs/network/SecureNet/src/SecureClient.cpp"
    replace(root,p,"#include <wolfssl/ssl.h>", """#include <wolfssl/ssl.h>
#include <wolfssl/wolfcrypt/hash.h>
#if !defined(WOLFSSL_SHA384) || !defined(WOLFSSL_SHA512)
#error "KLP requires SHA-384 and SHA-512 for certificate verification"
#endif
#if defined(NO_ASN_TIME) || defined(NO_ASN_TIME_CHECK)
#error "KLP requires certificate validity-period verification"
#endif""")
    replace(root,p,"""  } else if (_rootCA) {
    wolfSSL_CTX_load_verify_buffer(ctx, reinterpret_cast<const unsigned char*>(_rootCA),
                                   strlen(_rootCA), WOLFSSL_FILETYPE_PEM);
  }""", """  } else {
    // Check the linked wolfCrypt implementation, not just this TU's macros.
    // Log only algorithm support and errors, never credentials or HTTP URLs.
    static const bool certificateHashesAvailable = [] {
      const int sha384 = wc_HashGetDigestSize(WC_HASH_TYPE_SHA384);
      const int sha512 = wc_HashGetDigestSize(WC_HASH_TYPE_SHA512);
      if (Serial) Serial.printf("[KLP TLS] certificate hashes SHA-384=%d SHA-512=%d\\n", sha384, sha512);
      return sha384 == 48 && sha512 == 64;
    }();
    if (!certificateHashesAvailable) {
      if (Serial) Serial.println("[KLP TLS] required certificate hash algorithm unavailable");
      stop();
      return 0;
    }
    wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_PEER, nullptr);
    const int caResult = _rootCA ? wolfSSL_CTX_load_verify_buffer(ctx, reinterpret_cast<const unsigned char*>(_rootCA),
                                                                 strlen(_rootCA), WOLFSSL_FILETYPE_PEM) : 0;
    if (caResult != WOLFSSL_SUCCESS) {
      if (Serial) Serial.printf("[KLP TLS] CA bundle load failed: %d\\n", caResult);
      stop();
      return 0;
    }
  }""")
    replace(root,p,"  if (!_insecure) wolfSSL_check_domain_name(ssl, host);","""  if (!_insecure && wolfSSL_check_domain_name(ssl, host) != WOLFSSL_SUCCESS) {
    if (Serial) Serial.println("[KLP TLS] hostname verification setup failed");
    stop();
    return 0;
  }""")
    replace(root,p,'      if (Serial) Serial.printf("[SecureClient] wolfSSL_connect failed (%s): %d\\n", label, err);',"""      if (Serial) {
        char errorText[128] = {};
        wolfSSL_ERR_error_string_n(static_cast<unsigned long>(err), errorText, sizeof(errorText));
        Serial.printf("[SecureClient] wolfSSL_connect failed (%s): %d (%s), verify=%s, free heap=%u, max block=%u\\n",
                      label, err, errorText, _insecure ? "disabled" : "required",
                      (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
      }""")
    p = "src/network/OtaUpdater.h"
    replace(root,p,"#include <string>","#include <string>\n#include <array>\n#include <cstdint>")
    replace(root,p,"  size_t otaSize = 0;","  size_t otaSize = 0;\n  std::array<uint8_t,32> expectedDigest{};")
    replace(root,p,"    WRONG_DEVICE_ERROR,","    WRONG_DEVICE_ERROR,\n    LOW_BATTERY_ERROR,")
    p = "src/network/OtaUpdater.cpp"
    replace(root,p,"#include <ReleaseJsonParser.h>","#include <HalPowerManager.h>\n#include <mbedtls/sha256.h>\n#include \"klp/OtaFeed.h\"\n#include \"klp/Version.h\"\n#include \"klp/VerifiedOta.h\"")
    file = root / p
    text = file.read_text()
    start = text.index("namespace {\nconstexpr char latestReleaseUrl")
    end = text.index("const std::string& OtaUpdater::getLatestVersion()")
    text = text[:start] + '''namespace {
constexpr char releaseRoot[] = "https://github.com/DitisKees/KoboLogicPuzzles/releases/download/";
}
OtaUpdater::OtaUpdaterError OtaUpdater::checkForUpdate() {
  updateAvailable = false;
  latestVersion.clear();
  otaUrl.clear();
  otaSize = totalSize = processedSize = 0;
  char buffer[256];
  size_t used = 0;
  const std::string feed = std::string(releaseRoot) + "esp32-ota/manifest-eego_a4.txt";
  if (!klp::downloadVerifiedOta(feed, [&](const uint8_t* bytes, size_t len) {
        if (len > sizeof(buffer)-used) return false;
        std::memcpy(buffer+used,bytes,len);
        used += len;
        return true;
      })) return HTTP_ERROR;
  klp::Manifest manifest;
  if (!klp::parseManifest(std::string_view(buffer,used),manifest)) return JSON_PARSE_ERROR;
  latestVersion = std::string(manifest.version);
  if (!klp::isNewer(latestVersion,klp::firmwareVersion)) return NO_UPDATE;
  if (board_tag::boardNameLen()!=7 || std::memcmp(board_tag::boardName(),"eego_a4",7)!=0)
    return WRONG_DEVICE_ERROR;
  otaUrl = std::string(releaseRoot) + "esp32-v" + latestVersion +
           "/kobologicpuzzles-" + latestVersion + "-eego_a4.bin";
  expectedDigest = manifest.digest;
  otaSize = totalSize = manifest.size;
  updateAvailable = true;
  return OK;
}
bool OtaUpdater::isUpdateNewer() const {
  return updateAvailable && klp::isNewer(latestVersion,klp::firmwareVersion);
}

''' + text[end:]
    file.write_text(text)
    replace(root,p,"""  // ourselves and stream the firmware through HttpDownloader, which runs over
  // wolfSSL when FREEINK_NET_WOLFSSL is set, reusing its redirect handling for the
  // GitHub -> CDN hop.""","""  // ourselves and stream through KLP's verified HTTPS transport, restricting
  // redirects to GitHub release hosts and requiring certificate validation.""")
    replace(root,p,"HttpDownloader::fetchUrl(otaUrl,", "klp::downloadVerifiedOta(otaUrl,")
    replace(root,p,"  if (!updatePartition) {","  uint16_t battery = 0;\n  if (!powerManager.readBatteryPercentage(battery) || battery < 40) return LOW_BATTERY_ERROR;\n  if (!updatePartition || otaSize == 0 || otaSize > updatePartition->size) {")
    replace(root,p,"esp_ota_begin(updatePartition, OTA_SIZE_UNKNOWN, &otaHandle)","esp_ota_begin(updatePartition, otaSize, &otaHandle)")
    replace(root,p,"  board_tag::Scanner tagScanner;","""  board_tag::Scanner tagScanner;
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  if (mbedtls_sha256_starts(&sha,0) != 0) {
    mbedtls_sha256_free(&sha);
    esp_ota_abort(otaHandle);
    return INTERNAL_UPDATE_ERROR;
  }""")
    replace(root,p,"    if (hdrLen < sizeof(hdr)) {","    if (len > otaSize-processedSize || mbedtls_sha256_update(&sha,data,len)!=0) return false;\n    if (hdrLen < sizeof(hdr)) {")
    replace(root,p,"  if (wrongChip || tagScanner.mismatch()) {","""  std::array<uint8_t,32> actualDigest{};
  const bool digestOk = mbedtls_sha256_finish(&sha,actualDigest.data()) == 0 && actualDigest == expectedDigest;
  mbedtls_sha256_free(&sha);
  if (wrongChip || tagScanner.mismatch()) {""")
    replace(root,p,"  if (!fetchOk || !flashOk) {","  if (!fetchOk || !flashOk || processedSize != otaSize || !digestOk) {")
    
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("checkout", type=Path)
    args = parser.parse_args()
    root = args.checkout.resolve()
    head = subprocess.check_output(["git","-C",str(root),"rev-parse","HEAD"],text=True).strip()
    if head != UPSTREAM:
        raise SystemExit(f"Wrong CrossPoint base: {head}, expected {UPSTREAM}")
    if subprocess.check_output(["git","-C",str(root),"status","--porcelain"],text=True).strip():
        raise SystemExit("Use a clean CrossPoint checkout")
    apply_overlay(root)
    apply_edge_gestures(root, replace)
    apply_resource_compression(root)
    print(f"Prepared CrossPoint {head} for EEGOREAD A4")

if __name__ == "__main__":
    main()
