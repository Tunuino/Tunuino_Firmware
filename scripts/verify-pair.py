#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Fail closed unless generated INI/header and linked firmware have the same signature."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile

def verified_signature(binary: bytes, ini: str, header: str) -> str:
    ini_matches = re.findall(r'(?im)^\s*signature\s*=\s*"([^"\r\n]+)"\s*(?:;[^\r\n]*)?$', ini)
    header_matches = re.findall(r'(?m)^\s*#define\s+TS_SIGNATURE\s+"([^"\r\n]+)"\s*$', header)
    if len(ini_matches) != 1 or len(header_matches) != 1 or ini_matches[0] != header_matches[0]:
        raise ValueError("Definition and generated firmware header signatures differ or are ambiguous")
    sig = ini_matches[0]
    if not re.fullmatch(r"Tunuino [^\s]+\.proteus_f4\.\d+", sig):
        raise ValueError("Unexpected target signature: " + sig)
    if sig.encode("ascii") + b"\0" not in binary:
        raise ValueError("Exact signature is absent from linked firmware binary")
    if b"Tunuino\0" not in binary or "Tunuino Engine Management ECU".encode("utf-16le") not in binary:
        raise ValueError("Tunuino firmware title or USB product brand is absent")
    if len(binary) < 32768 or len(binary) > 2 * 1024 * 1024:
        raise ValueError("Unexpected Proteus F4 image size")
    return sig

def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()

def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("bin", "ini", "header", "out"):
        parser.add_argument("--" + name, type=Path, required=True)
    for name in ("source-commit", "pipeline-commit", "version"):
        parser.add_argument("--" + name, required=True)
    args = parser.parse_args()
    binary, ini = args.bin.read_bytes(), args.ini.read_bytes()
    # The rusEFI generator emits TS definitions with legacy one-byte characters.
    # Only ASCII signature syntax is inspected; preserve the original INI bytes exactly.
    signature = verified_signature(binary, ini.decode("latin-1"), args.header.read_text(encoding="latin-1"))
    for ref in (args.source_commit, args.pipeline_commit):
        if not re.fullmatch(r"[a-f0-9]{40}", ref):
            raise ValueError("Invalid source revision")
    if not re.fullmatch(r"\d+\.\d+\.\d+(?:-[a-zA-Z0-9.-]+)?", args.version):
        raise ValueError("Invalid firmware package version")
    names = {"Tunuino_Proteus_F4.bin": binary, "Tunuino_Proteus_F4.ini": ini}
    manifest = {
        "package_version": args.version,
        "product": "Tunuino",
        "board": "proteus_f4",
        "target": "ARCH_STM32F4",
        "signature": signature,
        "upstream_source": "https://github.com/rusefi/rusefi",
        "upstream_commit": args.source_commit,
        "corresponding_source": "https://github.com/rusefi/rusefi/tree/" + args.source_commit,
        "pipeline_commit": args.pipeline_commit,
        "branding_patch_source": "https://github.com/Tunuino/Tunuino_Firmware/tree/" + args.pipeline_commit + "/patches",
        "image": "upstream deliver/rusefi.bin (includes OpenBLT for Proteus F4)",
        "hardware_validated": False,
        "files": {name: {"bytes": len(data), "sha256": digest(data)} for name, data in names.items()},
    }
    args.out.mkdir(parents=True, exist_ok=True)
    # Stage only verified files, so an invalid pair cannot become an Actions artifact.
    with tempfile.TemporaryDirectory(dir=args.out.parent) as tmp:
        stage = Path(tmp)
        for name, data in names.items():
            (stage / name).write_bytes(data)
        (stage / "BUILD-INFO.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
        (stage / "SHA256SUMS").write_text("".join(f"{digest(data)}  {name}\n" for name, data in names.items()), encoding="utf-8")
        for path in stage.iterdir():
            shutil.move(str(path), str(args.out / path.name))
    print("Verified firmware and INI signature:", signature)
    print("Firmware image:", len(binary), "bytes")

if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError) as error:
        print("Pair validation failed:", error, file=sys.stderr)
        sys.exit(1)
