"""Regression tests for normal PE imports and explicitly runtime-loaded DLLs."""
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from package import copy_windows_runtime


class WindowsRuntimeTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.msys = self.root / "msys"
        self.bin = self.msys / "ucrt64/bin"
        self.bin.mkdir(parents=True)
        self.dist = self.root / "dist"
        self.dist.mkdir()
        self.system = self.root / "Windows/System32"
        self.system.mkdir(parents=True)
        (self.system / "KERNEL32.dll").touch()
        self.binary = self.root / "program.exe"
        self.binary.touch()
        self.imports = {
            "program.exe": ["SDL2.dll", "libstdc++-6.dll", "KERNEL32.dll"],
            # SDL3 is deliberately absent from the PE imports for SDL2.
            "sdl2.dll": ["KERNEL32.dll"],
            "sdl3.dll": ["libiconv-2.dll", "api-ms-win-crt-runtime-l1-1-0.dll"],
            "libstdc++-6.dll": ["libgcc_s_seh-1.dll"],
            "libgcc_s_seh-1.dll": [],
            "libiconv-2.dll": [],
        }
        for name in ("SDL2.dll", "SDL3.dll", "libstdc++-6.dll", "libgcc_s_seh-1.dll",
                     "libiconv-2.dll", "unrelated.dll"):
            (self.bin / name).write_bytes(name.encode())
        self.visited = []

    def objdump(self, args, **kwargs):
        name = Path(args[-1]).name.lower()
        self.visited.append(name)
        return "".join(f"\tDLL Name: {dependency}\n" for dependency in self.imports[name])

    def collect(self):
        with patch.dict(os.environ, {"SystemRoot": str(self.system.parent)}), \
             patch("package.subprocess.check_output", side_effect=self.objdump):
            copy_windows_runtime(self.binary, self.dist, self.msys)

    def test_dynamic_sdl3_and_transitive_imports_are_bundled(self):
        self.collect()
        self.assertEqual({p.name.lower() for p in self.dist.iterdir()},
                         {"sdl2.dll", "sdl3.dll", "libstdc++-6.dll",
                          "libgcc_s_seh-1.dll", "libiconv-2.dll"})
        self.assertEqual(self.visited.count("sdl2.dll"), 1)
        self.assertEqual(self.visited.count("sdl3.dll"), 1)

    def test_missing_dynamic_sdl3_fails_packaging(self):
        (self.bin / "SDL3.dll").unlink()
        with self.assertRaisesRegex(RuntimeError, "Required SDL runtime missing.*SDL3.dll"):
            self.collect()

    def test_missing_transitive_sdl3_dependency_fails_packaging(self):
        (self.bin / "libiconv-2.dll").unlink()
        with self.assertRaisesRegex(RuntimeError, "Unresolved Windows runtime dependency libiconv-2.dll"):
            self.collect()


if __name__ == "__main__":
    unittest.main()
