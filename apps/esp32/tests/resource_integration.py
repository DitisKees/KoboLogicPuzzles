"""Compare the packed firmware's actual resource runtime to pinned upstream.

Run after prepare.py from the repository root. CI uses git HEAD as the
unmodified reference; --reference is useful for source archive host tests.
"""
import argparse
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile

HERE = Path(__file__).resolve().parent


def run(*args, **kwargs):
    subprocess.run([str(x) for x in args], check=True, **kwargs)


def compare(upstream, reference=None):
    with tempfile.TemporaryDirectory(prefix="klp-resources-") as directory:
        work = Path(directory)
        original = work / "original"
        original.mkdir()
        original_dirs = ["scripts/gen_i18n.py", "lib/I18n/I18n.h", "lib/I18n/I18n.cpp",
                         "lib/Epub/Epub/hyphenation"]
        if reference:
            for path in original_dirs:
                src, dst = reference / path, original / path
                dst.parent.mkdir(parents=True, exist_ok=True)
                if src.is_dir():
                    shutil.copytree(src, dst)
                else:
                    shutil.copy2(src, dst)
        else:
            archive = work / "original.tar"
            with archive.open("wb") as stream:
                run("git", "-C", upstream, "archive", "HEAD", *original_dirs, stdout=stream)
            with tarfile.open(archive) as tar:
                tar.extractall(original, filter="data")

        # Feed both versions the same resolved source scan; each generator uses
        # upstream's original translations and English fallback/offset logic.
        translations = upstream / "lib/I18n/translations"
        sources = [upstream / "src", upstream / "lib"]
        corpus = work / "words.txt"
        tags = {"english": "en", "french": "fr", "german": "de", "italian": "it",
                "polish": "pl", "portuguese": "pt", "russian": "ru", "spanish": "es", "swedish": "sv"}
        with corpus.open("w", encoding="utf-8") as out:
            for name, tag in tags.items():
                rows = (upstream / "test/hyphenation_eval/resources" / f"{name}_hyphenation_tests.txt").read_text(
                    encoding="utf-8").splitlines()
                for row in rows:
                    if row and not row.startswith("#"):
                        out.write(f"{tag}\t{row.split('|')[0].strip()}\n")

        uzlib = upstream / "lib/uzlib/src"
        inflate = upstream / "lib/InflateReader"
        run("gcc", "-std=c99", "-O2", "-I", uzlib, "-c", uzlib / "tinflate.c", "-o", work / "tinflate.o")
        for packed, root in ((False, original), (True, upstream)):
            prefix = "packed" if packed else "original"
            i18n = work / prefix / "i18n"
            i18n.mkdir(parents=True)
            for path in ("I18n.h", "I18n.cpp"):
                shutil.copy2(root / "lib/I18n" / path, i18n / path)
            with (work / f"{prefix}-generator.log").open("w") as log:
                run("python3", root / "scripts/gen_i18n.py", translations, i18n,
                    "--strip-unused", "--src-dirs", *sources, stdout=log)
            hyphenation = root / "lib/Epub/Epub/hyphenation"
            cmd = ["g++", "-std=c++20", "-O2", "-Wall", "-Wextra",
                   "-I", i18n, "-I", root / "lib/Epub", "-I", upstream / "lib/Utf8",
                   HERE / "resource_driver.cpp", i18n / "I18n.cpp", i18n / "I18nStrings.cpp",
                   *sorted(hyphenation.glob("*.cpp")), upstream / "lib/Utf8/Utf8.cpp"]
            if packed:
                resources = upstream / "lib/KlpResources"
                cmd += ["-DKLP_PACKED", "-I", HERE / "resource_stubs", "-I", resources,
                        "-I", uzlib, "-I", inflate, resources / "KlpResourceLoader.cpp",
                        inflate / "InflateReader.cpp", work / "tinflate.o"]
            exe = work / f"{prefix}-driver"
            run(*cmd, "-o", exe)
            with (work / f"{prefix}.bin").open("wb") as output:
                run(exe, corpus, stdout=output)
        if (work / "original.bin").read_bytes() != (work / "packed.bin").read_bytes():
            raise AssertionError("Packed runtime differs from original upstream resources")
        print("Original and packed firmware resource outputs are byte-for-byte identical.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("upstream", type=Path)
    parser.add_argument("--reference", type=Path)
    args = parser.parse_args()
    compare(args.upstream.resolve(), args.reference.resolve() if args.reference else None)
