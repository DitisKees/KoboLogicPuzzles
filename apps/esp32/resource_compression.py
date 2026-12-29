"""Lossless A4 resource packing, applied to the pinned upstream source.

Keep upstream's language IDs, picker, offsets, English fallbacks and original
Liang trie format. Generated data are rebuilt from the upstream inputs; no
large generated blobs or forked translation files are maintained here.
"""
from pathlib import Path
import re
import shutil
import zlib

HERE = Path(__file__).resolve().parent


def packed_cpp(name, raw):
    """Emit a raw-DEFLATE array and its uncompressed size/checksum descriptor."""
    compressor = zlib.compressobj(9, zlib.DEFLATED, -15)
    packed = compressor.compress(raw) + compressor.flush()
    if not raw or zlib.decompress(packed, -15) != raw:
        raise ValueError(f"Failed round-trip for {name}")
    checksum = 2166136261
    for byte in raw:
        checksum = ((checksum ^ byte) * 16777619) & 0xFFFFFFFF
    lines = [f"alignas(4) constexpr uint8_t {name}_BYTES[] = {{"]
    for i in range(0, len(packed), 16):
        lines.append("    " + ", ".join(f"0x{b:02x}" for b in packed[i:i+16]) + ",")
    lines.extend(["};",
                  f"const klp::PackedResource {name} = "
                  f"{{{name}_BYTES, sizeof({name}_BYTES), {len(raw)}u, 0x{checksum:08x}u}};"])
    return lines


def replace(root, path, old, new, count=1):
    file = root / path
    source = file.read_text()
    if source.count(old) != count:
        raise RuntimeError(f"Unexpected upstream resource context: {path}: {old[:90]!r}")
    file.write_text(source.replace(old, new))


def apply_i18n(root):
    p = "scripts/gen_i18n.py"
    # Install the same build-time packer in the upstream script. Using the
    # already-resolved Python strings avoids reparsing escaped C++ literals and
    # retains the upstream generator's unused-key and English-dedup logic.
    import inspect
    replace(root, p, "import re\n", "import re\nimport zlib\n")
    replace(root, p, "def generate_strings_cpp(\n",
            inspect.getsource(packed_cpp) + "\n\ndef generate_strings_cpp(\n")
    replace(root, p, '        "#include <cstdint>",\n',
            '        "#include <cstdint>",\n        \'#include "KlpResourceData.h"\',\n')
    replace(root, p, '        lines.append(f"extern const char STRINGS_{code}_DATA[];")',
            '''        if code == "EN":
            lines.append(f"extern const char STRINGS_{code}_DATA[];")
        else:
            lines.append(f"extern const klp::PackedResource STRINGS_{code}_DATA;")''', count=2)
    replace(root, p, '    lines.append("  const uint16_t* offsets;")',
            '''    lines.append("  const uint16_t* offsets;")
    lines.append("  const klp::PackedResource* packed = nullptr;")''')
    replace(root, p, '''        lines.append(
            f"      return {{i18n_strings::STRINGS_{code}_DATA, i18n_strings::OFFSETS_{code}}};"
        )''',
            '''        if code == "EN":
            lines.append(
                f"      return {{i18n_strings::STRINGS_{code}_DATA, i18n_strings::OFFSETS_{code}}};"
            )
        else:
            lines.append(
                f"      return {{nullptr, i18n_strings::OFFSETS_{code}, &i18n_strings::STRINGS_{code}_DATA}};"
            )''')
    replace(root, p, '''        lines.append(f"const char STRINGS_{code}_DATA[] =")
        for text in blob_strings:
            _append_string_data_entry(lines, text)
        if not blob_strings:
            _append_string_data_entry(lines, "")
        lines.append(";")''',
            '''        if is_english:
            # English is always resident, including when PSRAM is unavailable.
            lines.append(f"const char STRINGS_{code}_DATA[] =")
            for text in blob_strings:
                _append_string_data_entry(lines, text)
            if not blob_strings:
                _append_string_data_entry(lines, "")
            lines.append(";")
        else:
            # Preserve the C++ string blob's explicit separators AND its
            # implicit final NUL (including the all-English-fallback case).
            raw = b"".join(s.encode("utf-8") + b"\\0" for s in (blob_strings or [""])) + b"\\0"
            lines.extend(packed_cpp(f"STRINGS_{code}_DATA", raw))''')
    p = "lib/I18n/I18n.h"
    replace(root, p, "#include <cstdint>", "#include <atomic>\n#include <cstdint>")
    replace(root, p, "Language getLanguage() const { return _language; }\n  void setLanguage(Language lang);",
            "Language getLanguage() const { return _language.load(); }\n"
            "  // On failure leave the current language and all existing strings intact.\n"
            "  bool setLanguage(Language lang);")
    replace(root, p, "Language _language;", "std::atomic<Language> _language;")
    p = "lib/I18n/I18n.cpp"
    replace(root, p, "#include <cstddef>", "#include <KlpResourceLoader.h>\n#include <Logging.h>\n\n#include <array>\n#include <cstddef>")
    replace(root, p, "using namespace i18n_strings;", '''using namespace i18n_strings;

namespace {
// I18n::get returns borrowed const char* pointers; screen widgets and settings
// rows may retain them across language changes. Keep each visited translation
// alive for this boot, never evict a published pointer. Only selected
// languages allocate, at most one buffer per compiled language, in PSRAM.
std::array<HalMemory::PsramBuffer, getLanguageCount()>& languageCache() {
  static std::array<HalMemory::PsramBuffer, getLanguageCount()> cache;
  return cache;
}
}  // namespace''')
    replace(root, p, "  const LangStrings lang = getLanguageStrings(_language);",
            "  const auto current = getLanguage();\n  const LangStrings lang = getLanguageStrings(current);")
    replace(root, p, "  return lang.data + off;",
            '''  if (lang.data) return lang.data + off;
  const auto& buffer = languageCache()[static_cast<size_t>(current)];
  // Successful setLanguage publishes only fully verified buffers.
  if (!buffer) return STRINGS_EN_DATA + OFFSETS_EN[index];
  return reinterpret_cast<const char*>(buffer.get()) + off;''')
    replace(root, p, '''void I18n::setLanguage(Language lang) {
  if (lang >= Language::_COUNT) {
    return;
  }
  _language = lang;
}''',
            '''bool I18n::setLanguage(Language lang) {
  if (lang >= Language::_COUNT) return false;
  const auto strings = getLanguageStrings(lang);
  if (strings.packed) {
    auto& buffer = languageCache()[static_cast<size_t>(lang)];
    if (!buffer) {
      buffer = klp::unpackResource(*strings.packed);
      if (!buffer) {
        LOG_ERR("I18N", "Cannot load language %u (%u bytes)", static_cast<unsigned>(lang),
                static_cast<unsigned>(strings.packed->size));
        return false;
      }
    }
  }
  // Selection is performed on the main task under the existing render lock.
  // Publish only after initialization; readers never observe a partial buffer.
  _language.store(lang);
  return true;
}''')
    p = "src/activities/settings/LanguageSelectActivity.h"
    replace(root, p, "  freeink::ui::ListItem rowItems[totalItems]{};",
            "  bool languageLoadFailed = false;\n  freeink::ui::ListItem rowItems[totalItems]{};")
    p = "src/activities/settings/LanguageSelectActivity.cpp"
    replace(root, p, "const char* LanguageSelectActivity::headerTitle() const { return tr(STR_LANGUAGE); }",
            '''const char* LanguageSelectActivity::headerTitle() const {
  return languageLoadFailed ? tr(STR_MEMORY_ERROR) : tr(STR_LANGUAGE);
}''')
    replace(root, p, '''  {
    RenderLock lock(*this);
    I18N.setLanguage(static_cast<Language>(langIndex));
  }

  SETTINGS.language''',
            '''  {
    RenderLock lock(*this);
    languageLoadFailed = !I18N.setLanguage(static_cast<Language>(langIndex));
  }
  if (languageLoadFailed) {
    requestUpdate();
    return;  // Stay in the picker; do not overwrite the saved language.
  }

  SETTINGS.language''')


def pack_dictionary(header):
    """Validate the pinned generated trie format before replacing its byte array."""
    content = header.read_text()
    match = re.fullmatch(
        r'(.*?)(alignas\(4\) constexpr uint8_t (\w+)_trie_data\[\] = \{\n)'
        r'([\s0-9a-fA-Fx,]+)\};\n\n'
        r'constexpr SerializedHyphenationPatterns \3_patterns = \{\n'
        r'\s*(0x[0-9a-fA-F]+)u,\n\s*\3_trie_data,\n\s*sizeof\(\3_trie_data\),\n\};\s*',
        content, re.DOTALL)
    if not match:
        raise ValueError(f"Unexpected serialized dictionary format: {header}")
    prefix, _, code, data, root = match.groups()
    tokens = data.split(",")
    if tokens[-1].strip() or any(not re.fullmatch(r"0x[0-9a-fA-F]{2}", token.strip()) for token in tokens[:-1]):
        raise ValueError(f"Unexpected dictionary byte list: {header}")
    if header.name != f"hyph-{code}.trie.h":
        raise ValueError(f"Unexpected dictionary name: {header}")
    raw = bytes(int(token.strip(), 16) for token in tokens[:-1])
    if not raw or int(root, 16) >= len(raw):
        raise ValueError(f"Invalid dictionary root: {header}")
    packed = packed_cpp(f"{code}_packed", raw)
    return prefix + "\n".join(packed) + (
        f"\n\nconst PackedHyphenationPatterns {code}_patterns = "
        f"{{{root}u, {code}_packed}};\n"
    )


def apply_hyphenation(root):
    base = "lib/Epub/Epub/hyphenation/"
    p = base + "SerializedHyphenationTrie.h"
    replace(root, p, "#include <cstdint>", '#include <cstdint>\n\n#include <KlpResourceData.h>')
    file = root / p
    file.write_text(file.read_text() + '''
// The original serialized data are reconstructed unchanged before evaluation.
struct PackedHyphenationPatterns {
  size_t rootOffset;
  klp::PackedResource resource;
};
''')
    directory = root / base / "generated"
    headers = sorted(directory.glob("hyph-*.trie.h"))
    if not headers:
        raise RuntimeError("No upstream hyphenation dictionaries found")
    for header in headers:
        header.write_text(pack_dictionary(header))
    p = base + "LanguageHyphenator.h"
    replace(root, p, "const SerializedHyphenationPatterns& patterns,", "const PackedHyphenationPatterns& patterns,")
    replace(root, p, '''  std::vector<size_t> breakIndexes(const std::vector<CodepointInfo>& cps) const {
    return liangBreakIndexes(cps, patterns_, config_);
  }''',
            '''  bool prepare() const;
  static void releaseCache();
  std::vector<size_t> breakIndexes(const std::vector<CodepointInfo>& cps) const;''')
    replace(root, p, "const SerializedHyphenationPatterns& patterns_;", "const PackedHyphenationPatterns& patterns_;")
    p = base + "LanguageRegistry.cpp"
    replace(root, p, "#include <algorithm>", "#include <KlpResourceLoader.h>\n#include <Logging.h>\n\n#include <algorithm>")
    replace(root, p, "namespace {\n", '''namespace {
// The parser runs under the reader's existing render lock. A single decoded
// trie is shared by the stable LanguageHyphenator objects; no reader holds
// a raw trie pointer beyond a synchronous breakIndexes call.
HalMemory::PsramBuffer activeBuffer;
const PackedHyphenationPatterns* activeKey = nullptr;
SerializedHyphenationPatterns activePatterns{};

''')
    replace(root, p, "}  // namespace\n\nconst LanguageHyphenator* getLanguageHyphenatorForPrimaryTag",
            '''}  // namespace

void LanguageHyphenator::releaseCache() {
  activeKey = nullptr;
  activePatterns = {};
  activeBuffer.reset();
}

bool LanguageHyphenator::prepare() const {
  if (activeKey == &patterns_) return true;
  releaseCache();  // Do not transiently allocate two dictionaries.
  auto buffer = klp::unpackResource(patterns_.resource);
  if (!buffer || patterns_.rootOffset >= patterns_.resource.size) {
    LOG_ERR("HYPH", "Cannot load dictionary (%u bytes)", static_cast<unsigned>(patterns_.resource.size));
    return false;
  }
  activeBuffer = std::move(buffer);
  activePatterns = {patterns_.rootOffset, activeBuffer.get(), patterns_.resource.size};
  activeKey = &patterns_;
  return true;
}

std::vector<size_t> LanguageHyphenator::breakIndexes(const std::vector<CodepointInfo>& cps) const {
  if (!prepare()) return {};
  return liangBreakIndexes(cps, activePatterns, config_);
}

const LanguageHyphenator* getLanguageHyphenatorForPrimaryTag''')
    p = base + "Hyphenator.h"
    replace(root, p, "  static void setPreferredLanguage(const std::string& lang);",
            "  static bool setPreferredLanguage(const std::string& lang);\n  static void releaseLanguage();")
    p = base + "Hyphenator.cpp"
    replace(root, p,
            "void Hyphenator::setPreferredLanguage(const std::string& lang) { cachedHyphenator_ = hyphenatorForLanguage(lang); }",
            '''bool Hyphenator::setPreferredLanguage(const std::string& lang) {
  const auto* next = hyphenatorForLanguage(lang);
  if (!next) {
    releaseLanguage();
    return true;  // Unknown language retains the original no-pattern fallback.
  }
  cachedHyphenator_ = nullptr;
  if (!next->prepare()) return false;
  cachedHyphenator_ = next;
  return true;
}

void Hyphenator::releaseLanguage() {
  cachedHyphenator_ = nullptr;
  LanguageHyphenator::releaseCache();
}''')
    p = "lib/Epub/Epub/Section.cpp"
    replace(root, p, '''  buildComplete_ = false;
  builtPageCount_ = 0;
  // Pages from a loaded partial''',
            '''  // Check allocation before touching any existing layout/cache files. Even
  // with optional hyphenation disabled, upstream can split oversized words.
  // A memory failure must not silently commit a differently laid-out book.
  if (!Hyphenator::setPreferredLanguage(epub->getLanguage())) return false;
  buildComplete_ = false;
  builtPageCount_ = 0;
  // Pages from a loaded partial''')
    replace(root, p, "  Hyphenator::setPreferredLanguage(epub->getLanguage());\n", "")
    p = "src/activities/reader/EpubReaderActivity.cpp"
    replace(root, p, "#include <HalMemory.h>", "#include <HalMemory.h>\n#include <Epub/hyphenation/Hyphenator.h>")
    replace(root, p, "  section.reset();\n  CLIPPINGS.unload();",
            "  section.reset();\n  Hyphenator::releaseLanguage();\n  CLIPPINGS.unload();")


def apply_resource_compression(root):
    shutil.copytree(HERE / "resources", root / "lib/KlpResources")
    apply_i18n(root)
    apply_hyphenation(root)
