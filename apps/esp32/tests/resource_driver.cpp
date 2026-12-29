// Run twice against the original and compressed upstream implementation.
// Stdout is a deterministic byte-for-byte comparison, not a sampled checksum.
#include <I18n.h>
#include <I18nStrings.h>
#include <Epub/hyphenation/Hyphenator.h>
#include <Epub/hyphenation/LanguageRegistry.h>
#include <Epub/hyphenation/generated/hyph-de.trie.h>
#include <Epub/hyphenation/generated/hyph-en.trie.h>
#include <Epub/hyphenation/generated/hyph-es.trie.h>
#include <Epub/hyphenation/generated/hyph-fi.trie.h>
#include <Epub/hyphenation/generated/hyph-fr.trie.h>
#include <Epub/hyphenation/generated/hyph-it.trie.h>
#include <Epub/hyphenation/generated/hyph-pl.trie.h>
#include <Epub/hyphenation/generated/hyph-pt.trie.h>
#include <Epub/hyphenation/generated/hyph-ru.trie.h>
#include <Epub/hyphenation/generated/hyph-sv.trie.h>
#include <Epub/hyphenation/generated/hyph-uk.trie.h>

#include <cassert>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#ifdef KLP_PACKED
#include <KlpResourceLoader.h>
// Raw deflate is the only mode used by the resource loader.
extern "C" uint32_t uzlib_adler32(const void*, unsigned int, uint32_t) { std::abort(); }
extern "C" uint32_t uzlib_crc32(const void*, unsigned int, uint32_t) { std::abort(); }
#endif

static void emit(const char* bytes, size_t size) {
  std::cout << size << ':';
  std::cout.write(bytes, size);
}

static void emit(const char* text) { emit(text, std::strlen(text)); }

static void selectLanguage(Language lang) {
#ifdef KLP_PACKED
  assert(I18N.setLanguage(lang));
#else
  I18N.setLanguage(lang);
#endif
  assert(I18N.getLanguage() == lang);
}

static void selectDictionary(const std::string& tag) {
#ifdef KLP_PACKED
  assert(Hyphenator::setPreferredLanguage(tag));
#else
  Hyphenator::setPreferredLanguage(tag);
#endif
}

static void emitTranslations() {
#ifdef KLP_PACKED
  using namespace resource_test;
  assert(I18N.getLanguage() == Language::EN);
  assert(liveBytes == 0);
  failAllocation = true;
  const char* english = I18N.get(static_cast<StrId>(0));
  assert(!I18N.setLanguage(Language::NL));
  assert(I18N.getLanguage() == Language::EN);
  assert(I18N.get(static_cast<StrId>(0)) == english);
  assert(liveBytes == 0);
  failAllocation = false;
#endif
  std::vector<std::pair<const char*, std::string>> pointers;
  size_t checks = 0;
  for (uint8_t i = 0; i < getLanguageCount(); ++i) {
    const auto lang = static_cast<Language>(i);
    selectLanguage(lang);
    emit(LANGUAGE_CODES[i]);
    emit(I18N.getLanguageName(lang));
    emit(CHARACTER_SETS[i]);
    for (uint16_t id = 0; id < static_cast<uint16_t>(StrId::_COUNT); ++id) {
      auto* text = I18N.get(static_cast<StrId>(id));
      emit(text);
      pointers.emplace_back(text, text);
      ++checks;
    }
    assert(std::strcmp(I18N.get(StrId::_COUNT), "???") == 0);
  }
  // Old pointers remain valid (including English fallback strings), and
  // selecting any previously loaded language does not allocate again.
#ifdef KLP_PACKED
  const auto cached = liveBytes;
  const auto calls = allocations;
#endif
  for (int i = getLanguageCount() - 1; i >= 0; --i) selectLanguage(static_cast<Language>(i));
  for (const auto& entry : pointers) assert(entry.second == entry.first);
#ifdef KLP_PACKED
  assert(cached == liveBytes && calls == allocations);
  assert(allocations == getLanguageCount() - 1);
  assert(!I18N.setLanguage(Language::_COUNT));
  assert(I18N.getLanguage() == Language::EN);
  std::cerr << "UI translation PSRAM after visiting every language: " << cached << " bytes\n";
#endif
  std::cerr << checks << " translated string lookups\n";
}

#ifdef KLP_PACKED
static void emitTrie(const PackedHyphenationPatterns& packed) {
  const size_t before = resource_test::liveBytes;
  {
    auto output = klp::unpackResource(packed.resource);
    assert(output);
    std::cout << packed.rootOffset << ':';
    emit(reinterpret_cast<const char*>(output.get()), packed.resource.size);
  }
  assert(resource_test::liveBytes == before);
}
#else
static void emitTrie(const SerializedHyphenationPatterns& raw) {
  std::cout << raw.rootOffset << ':';
  emit(reinterpret_cast<const char*>(raw.data), raw.size);
}
#endif

static void emitBreaks(const std::string& word) {
  // Include fallback and non-fallback paths (including explicit hyphens).
  for (const bool fallback : {false, true}) {
    const auto breaks = Hyphenator::breakOffsets(word, fallback);
    std::cout << breaks.size() << ':';
    for (const auto& b : breaks) std::cout << b.byteOffset << ',' << b.requiresInsertedHyphen << ';';
  }
}

static void emitDictionaries(const char* corpus) {
  emitTrie(de_patterns); emitTrie(en_patterns); emitTrie(es_patterns);
  emitTrie(fi_patterns); emitTrie(fr_patterns); emitTrie(it_patterns);
  emitTrie(pl_patterns); emitTrie(pt_patterns); emitTrie(ru_patterns);
  emitTrie(sv_patterns); emitTrie(uk_patterns);

#ifdef KLP_PACKED
  using namespace resource_test;
  const auto baseline = liveBytes;
  auto bad = en_patterns.resource;
  bad.checksum ^= 1u;
  assert(!klp::unpackResource(bad));
  assert(liveBytes == baseline);
  bad = en_patterns.resource;
  bad.compressedSize = 1;
  assert(!klp::unpackResource(bad));
  assert(liveBytes == baseline);
  selectDictionary("en");
  assert(liveBytes == baseline + en_patterns.resource.size);
  const auto afterEnglish = allocations;
  selectDictionary("en-US");
  assert(allocations == afterEnglish);
  failAllocation = true;
  assert(!Hyphenator::setPreferredLanguage("de"));
  assert(liveBytes == baseline);
  // A failed selection is retryable; no stale trie pointer is reachable.
  failAllocation = false;
  selectDictionary("de");
  assert(liveBytes == baseline + de_patterns.resource.size);
  Hyphenator::releaseLanguage();
  assert(liveBytes == baseline);
#endif

  // Every dictionary, including Finnish and Ukrainian (which have no upstream
  // test corpus), and language normalization + unsupported-language fallback.
  const std::string words[] = {"hyphenation", "US-Satellitensystems", "l'état-major", "internationalisation",
      "all'improvviso", "Quadratkilometer", "sähkötekniikka", "kansainvälinen", "міжнародний",
      "программирование", "szczegółowy", "informação", "sjuksköterska", "extraordinario", "日本語"};
  for (const char* tag : {"de", "en", "es", "fi", "fr", "it", "pl", "pt", "ru", "sv", "uk",
                          "ENG", "de-DE", "fr_CA", "nl", "ko", ""}) {
    selectDictionary(tag);
    for (const auto& word : words) emitBreaks(word);
  }

  std::ifstream input(corpus);
  assert(input);
  std::string row;
  std::string current;
  size_t wordsChecked = 0;
  while (std::getline(input, row)) {
    const auto split = row.find('\t');
    assert(split != std::string::npos);
    const auto tag = row.substr(0, split);
    if (tag != current) {
      selectDictionary(tag);
      current = tag;
    }
    emitBreaks(row.substr(split + 1));
    ++wordsChecked;
  }
  std::cerr << wordsChecked << " upstream hyphenation words; all 11 tries compared\n";
#ifdef KLP_PACKED
  // Stable LanguageHyphenator objects also work when registry clients retain
  // pointers while alternating languages (and when allocators reuse addresses).
  const auto* german = getLanguageHyphenatorForPrimaryTag("de");
  const auto* french = getLanguageHyphenatorForPrimaryTag("fr");
  const auto cps = collectCodepoints("Quadratkilometer");
  const auto first = german->breakIndexes(cps);
  assert(!first.empty());
  french->breakIndexes(cps);
  assert(first == german->breakIndexes(cps));
  assert(liveBytes == baseline + de_patterns.resource.size);
  Hyphenator::releaseLanguage();
  assert(liveBytes == baseline);
  std::cerr << "All allocation, retry, pointer lifetime and release checks passed; peak PSRAM "
            << peakBytes << " bytes\n";
#endif
}

int main(int argc, char** argv) {
  assert(argc == 2);
  emitTranslations();
  emitDictionaries(argv[1]);
}
