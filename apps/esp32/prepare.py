"""Apply the KoboLogicPuzzles extension to the pinned CrossPoint checkout."""
import argparse
from pathlib import Path
import re
import shutil
import subprocess
from upstream_pins import load_pins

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
    # The native QA harness discovers the actual menu hit target; no change to hardware input.
    replace(root,p,"  GUI.drawButtonMenu(\n",'''#ifdef SIMULATOR
  const int puzzleRow = static_cast<int>(menuItems.size()) - 2;
  LOG_INF("KLP", "KLP_SIM_HOME list %d %d %d %d", pageWidth / 2,
          metrics.homeTopPadding + metrics.homeCoverTileHeight + metrics.homeMenuTopOffset +
              puzzleRow * (GUI.getMenuRowHeight(renderer) + metrics.menuSpacing) + GUI.getMenuRowHeight(renderer) / 2,
          pageWidth, pageHeight);
#endif
  GUI.drawButtonMenu(\n''')
    p = "src/components/CoverGridHomeUi.h"
    replace(root,p,"std::array<freeink::ui::TabItem, 5>","std::array<freeink::ui::TabItem, 6>")
    p = "src/components/CoverGridHomeUi.cpp"
    replace(root,p,"#include <I18n.h>","#include <I18n.h>\n#include <Logging.h>")
    replace(root,p,"TransferIcon, Settings2Icon","TransferIcon, nullptr, Settings2Icon")
    replace(root,p,"for (int i = 0; i < 5; ++i)","for (int i = 0; i < 6; ++i)")
    replace(root,p,"    const uint8_t* bitmap = icon == 2",'''    if (icon == 4) {
      const auto x = iconRect.x, y = iconRect.y, w = iconRect.width;
#ifdef SIMULATOR
      LOG_INF("KLP", "KLP_SIM_HOME grid %d %d %d %d", x+w/2, y+w/2,
              self.renderer.getScreenWidth(), self.renderer.getScreenHeight());
#endif
      self.renderer.drawRect(x+3,y+3,w-6,w-6);
      self.renderer.drawLine(x+w/2,y+3,x+w/2,y+w-4);
      self.renderer.drawLine(x+3,y+w/2,x+w-4,y+w/2);
      return true;
    }
    const uint8_t* bitmap = icon == 2''')
    p = "src/activities/settings/OtaUpdateActivity.cpp"
    replace(root,p,'#include "fontIds.h"','#include "fontIds.h"\n#include "klp/Version.h"')
    replace(root,p,"+ CROSSPOINT_VERSION).c_str()","+ klp::firmwareVersion).c_str()")
    replace(root,p,"failedDetail = res == OtaUpdater::WRONG_DEVICE_ERROR ? tr(STR_FIRMWARE_WRONG_DEVICE) : nullptr;","failedDetail = res == OtaUpdater::LOW_BATTERY_ERROR ? \"Charge battery to at least 40%\" :\n          (res == OtaUpdater::WRONG_DEVICE_ERROR ? tr(STR_FIRMWARE_WRONG_DEVICE) : nullptr);")
    p = "src/activities/settings/AboutActivity.cpp"
    replace(root,p,'#include "MappedInputManager.h"','#include "MappedInputManager.h"\n#include "klp/Version.h"')
    replace(root,p,"rowValues_[ITEM_FIRMWARE] = CROSSPOINT_VERSION;","rowValues_[ITEM_FIRMWARE] = std::string(CROSSPOINT_VERSION) + \" / KLP \" + klp::firmwareVersion;")
    # The SDK's verified path must fail on a rejected root bundle or hostname
    # setup failure, not merely rely on its default verification settings.
    # Do not change unrelated upstream clients that explicitly opt out.
    p = "freeink-sdk/libs/network/SecureNet/src/SecureClient.cpp"
    replace(root,p,"#include <wolfssl/ssl.h>", """#include <wolfssl/ssl.h>
#if defined(NO_ASN_TIME) || defined(NO_ASN_TIME_CHECK)
#error "KLP requires certificate validity-period verification"
#endif""")
    replace(root,p,"""  } else if (_rootCA) {
    wolfSSL_CTX_load_verify_buffer(ctx, reinterpret_cast<const unsigned char*>(_rootCA),
                                   strlen(_rootCA), WOLFSSL_FILETYPE_PEM);
  }""", """  } else {
    wolfSSL_CTX_set_verify(ctx, WOLFSSL_VERIFY_PEER, nullptr);
    if (!_rootCA || wolfSSL_CTX_load_verify_buffer(ctx, reinterpret_cast<const unsigned char*>(_rootCA),
                                                   strlen(_rootCA), WOLFSSL_FILETYPE_PEM) != WOLFSSL_SUCCESS) {
      stop();
      return 0;
    }
  }""")
    replace(root,p,"  if (!_insecure) wolfSSL_check_domain_name(ssl, host);","""  if (!_insecure && wolfSSL_check_domain_name(ssl, host) != WOLFSSL_SUCCESS) {
    stop();
    return 0;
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
    print(f"Prepared CrossPoint {head} for EEGOREAD A4")

if __name__ == "__main__":
    main()
