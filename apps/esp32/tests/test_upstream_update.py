import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from upstream_pins import load_pins
from upstream_update import CROSSPOINT, SIMULATOR, propose, next_version, tag_commit

OLD, NEW, SIM_OLD, SIM_NEW, TAG = "1"*40, "2"*40, "3"*40, "4"*40, "5"*40
PINS = {"crosspoint":{"release":"2.1.0","commit":OLD},"simulator":{"commit":SIM_OLD}}

def fixture(status="ahead", sim_status="ahead", prerelease=False, annotated=False, release_tag="v2.2.0"):
    data = {
        f"repos/{CROSSPOINT}/releases/latest": {"tag_name":release_tag,"draft":False,"prerelease":prerelease},
        f"repos/{CROSSPOINT}/releases/tags/{release_tag}": {"tag_name":release_tag,"draft":False,"prerelease":prerelease},
        f"repos/{CROSSPOINT}/git/ref/tags/{release_tag}": {"object":{"type":"tag" if annotated else "commit","sha":TAG if annotated else NEW}},
        f"repos/{CROSSPOINT}/git/tags/{TAG}": {"object":{"type":"commit","sha":NEW}},
        f"repos/{CROSSPOINT}/compare/{OLD}...{NEW}": {"status":status,"merge_base_commit":{"sha":OLD}},
        f"repos/{SIMULATOR}": {"default_branch":"main"},
        f"repos/{SIMULATOR}/commits/main": {"sha":SIM_NEW},
        f"repos/{SIMULATOR}/compare/{SIM_OLD}...{SIM_NEW}": {"status":sim_status,"merge_base_commit":{"sha":SIM_OLD}},
    }
    return data.__getitem__

class UpstreamTest(unittest.TestCase):
    def test_forward(self):
        self.assertEqual(propose(PINS,fixture(annotated=True)),{"crosspoint":{"release":"v2.2.0","commit":NEW},"simulator":{"commit":SIM_NEW}})
    def test_unchanged_or_older(self):
        self.assertIsNone(propose(PINS,fixture(status="behind")))
        self.assertIsNone(propose({"crosspoint":{"release":"v2.2.0","commit":NEW},"simulator":{"commit":SIM_OLD}},fixture()))
    def test_diverged(self):
        with self.assertRaises(ValueError): propose(PINS,fixture(status="diverged"))
        with self.assertRaises(ValueError): propose(PINS,fixture(sim_status="diverged"))
    def test_prerelease(self):
        with self.assertRaises(ValueError): propose(PINS,fixture(prerelease=True))
        self.assertEqual(propose(PINS,fixture(prerelease=True),tag="v2.2.0")["crosspoint"]["commit"],NEW)
    def test_simulator_retains_newer_pin(self):
        self.assertEqual(propose(PINS,fixture(sim_status="behind"))["simulator"]["commit"],SIM_OLD)
    def test_lock(self):
        self.assertEqual(len(load_pins()["crosspoint"]["commit"]),40)
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/"upstream.json"
            broken={"crosspoint":{"release":"2.1.0","commit":"main"},"simulator":{"commit":SIM_OLD}}
            p.write_text(json.dumps(broken))
            with self.assertRaises(ValueError): load_pins(p)
    def test_version(self):
        self.assertEqual(next_version("0.16.0"),"0.16.1")
        with self.assertRaises(ValueError): next_version("0.16.0-beta")
    def test_tag_not_commit(self):
        with self.assertRaises(ValueError):
            tag_commit(CROSSPOINT,"bad",lambda _:{"object":{"type":"blob","sha":NEW}})

if __name__=="__main__":
    unittest.main()
