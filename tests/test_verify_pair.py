# SPDX-License-Identifier: GPL-3.0-only
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("verify_pair", Path(__file__).parents[1] / "scripts" / "verify-pair.py")
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
verify = module.verified_signature

class PairTests(unittest.TestCase):
    def setUp(self):
        self.sig = "Tunuino master.2026.01.01.proteus_f4.123456"
        self.header = f'#define TS_SIGNATURE "{self.sig}"\n'
        self.ini = f'[TunerStudio]\nsignature = "{self.sig}" ; test\n'
        self.brand = b"Tunuino\0" + "Tunuino Engine Management ECU".encode("utf-16le")
        self.binary = b"\xff" * 32768 + self.sig.encode() + b"\0" + self.brand

    def test_matching(self):
        self.assertEqual(verify(self.binary, self.ini, self.header), self.sig)

    def test_legacy_ini_encoding(self):
        ini = self.ini.encode("ascii") + b"; Temperature tolerance \xb1 1 degree\n"
        self.assertEqual(verify(self.binary, ini.decode("latin-1"), self.header), self.sig)

    def test_wrong_ini(self):
        with self.assertRaises(ValueError):
            verify(self.binary, self.ini.replace("123456", "654321"), self.header)

    def test_wrong_brand(self):
        old = self.sig.replace("Tunuino", "rusEFI")
        with self.assertRaises(ValueError):
            verify(b"\xff" * 32768 + old.encode() + b"\0" + self.brand, self.ini.replace(self.sig, old), self.header.replace(self.sig, old))
    def test_missing_usb_brand(self):
        with self.assertRaises(ValueError):
            verify(b"\xff" * 32768 + self.sig.encode() + b"\0", self.ini, self.header)

    def test_wrong_board(self):
        sig = self.sig.replace("proteus_f4", "proteus_f7")
        with self.assertRaises(ValueError):
            verify(b"\xff" * 32768 + sig.encode() + b"\0", self.ini.replace(self.sig, sig), self.header.replace(self.sig, sig))

    def test_signature_absent(self):
        with self.assertRaises(ValueError):
            verify(b"\xff" * 32768, self.ini, self.header)

    def test_duplicate_signature(self):
        with self.assertRaises(ValueError):
            verify(self.binary, self.ini + self.ini, self.header)

if __name__ == "__main__":
    unittest.main()
