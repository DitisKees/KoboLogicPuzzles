import hashlib
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from release_verify import BOARD_TAG, MANIFEST_NAME, parse_manifest, verify_candidate, version_tuple


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name)
        self.version = "0.16.2"
        self.data = b"example-image" + BOARD_TAG
        self.firmware = self.directory / f"kobologicpuzzles-{self.version}-eego_a4.bin"
        self.manifest = self.directory / MANIFEST_NAME
        self.firmware.write_bytes(self.data)
        self.manifest.write_bytes(self.make_manifest(self.version, self.data))

    @staticmethod
    def make_manifest(version, data):
        return f"KLP-ESP32-1\n{version}\neego_a4\n{len(data)}\n{hashlib.sha256(data).hexdigest()}\n".encode()

    def test_candidate(self):
        self.assertTrue(verify_candidate(self.directory, self.version))

    def test_tampered_firmware(self):
        self.firmware.write_bytes(b"!" + self.data[1:])
        with self.assertRaises(ValueError):
            verify_candidate(self.directory, self.version)

    def test_wrong_board(self):
        self.data = b"not our board"
        self.firmware.write_bytes(self.data)
        self.manifest.write_bytes(self.make_manifest(self.version, self.data))
        with self.assertRaisesRegex(ValueError, "board tag"):
            verify_candidate(self.directory, self.version)

    def test_wrong_version(self):
        self.manifest.write_bytes(self.make_manifest("0.16.3", self.data))
        with self.assertRaisesRegex(ValueError, "versions differ"):
            verify_candidate(self.directory, self.version)

    def test_monotonic_and_idempotent(self):
        current = self.directory / "previous.txt"
        current.write_bytes(self.make_manifest("0.16.1", self.data))
        self.assertTrue(verify_candidate(self.directory, self.version, current))
        current.write_bytes(self.manifest.read_bytes())
        self.assertFalse(verify_candidate(self.directory, self.version, current))
        current.write_bytes(self.make_manifest("0.16.3", self.data))
        with self.assertRaisesRegex(ValueError, "must increase"):
            verify_candidate(self.directory, self.version, current)
        current.write_bytes(self.make_manifest(self.version, self.data + b"changed"))
        with self.assertRaisesRegex(ValueError, "must increase"):
            verify_candidate(self.directory, self.version, current)

    def test_invalid_manifest(self):
        for raw in (b"bad", b"", self.manifest.read_bytes() + b"extra\n",
                    self.manifest.read_bytes().replace(b"eego_a4", b"xteink_x4"),
                    self.manifest.read_bytes().replace(b"0.16.2", b"00.16.2")):
            with self.subTest(raw=raw):
                with self.assertRaises(ValueError):
                    parse_manifest(raw)

    def test_bad_version(self):
        for version in ("../main", "0.01.2", "1.2", "1.2.3-beta", "10000.0.0"):
            with self.assertRaises(ValueError):
                version_tuple(version)


if __name__ == "__main__":
    unittest.main()
