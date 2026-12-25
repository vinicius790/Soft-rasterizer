#!/usr/bin/env python3
"""Validate the repository's compact binary golden fixture."""
from pathlib import Path
import sys
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tests" / "support"))
import golden  # noqa: E402


class GoldenFixtureTests(unittest.TestCase):
    def test_fixture_header_and_size(self) -> None:
        blob = (ROOT / "tests" / "fixtures" / "vectors.bin").read_bytes()
        self.assertTrue(golden.check_header(blob))
        self.assertEqual(len(blob), 112_036)
        self.assertFalse(golden.check_header(b"BAD!"))

    def test_fixture_fingerprint(self) -> None:
        blob = (ROOT / "tests" / "fixtures" / "vectors.bin").read_bytes()
        self.assertEqual(golden.fnv1a64(blob), 0x5B368C5289DEFF35)


if __name__ == "__main__":
    unittest.main(verbosity=2)
