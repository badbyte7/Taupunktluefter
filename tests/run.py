#!/usr/bin/env python3
"""Builds the real sketch with faked hardware for the PC and runs the unit tests.

Usage: tests/run.py [sketch directory]
"""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

TESTS = Path(__file__).resolve().parent
SKETCH = TESTS.parent / "Taupunkt_Lueftung_3.00"

FUNCTION = re.compile(r"^((?:static )?(?:const )?\w+(?: \w+)* \*?\w+ ?\([^;{}()]*\))\s*\{", re.M)


def read(path):
    code = path.read_text()
    # Use the type sizes of the AVR, to also find overflows.
    code = code.replace("unsigned long", "uint32_t").replace("unsigned int", "uint16_t")
    code = code.replace("%lu", "%u")
    # AVR assembler
    return re.sub(r"asm volatile[^;]*;", "abort();", code)


def merge(sketch):
    """Does the same as the Arduino IDE: Merge all files and add the prototypes."""
    main = sketch / (sketch.name + ".ino")
    files = [main] + sorted(f for f in sketch.glob("*.ino") if f != main)
    codes = [read(f) for f in files]

    prototypes = "\n".join(p + ";" for c in codes for p in FUNCTION.findall(c))
    head, setup, tail = codes[0].partition("void setup()")
    if not setup:
        sys.exit("setup() not found")
    line = head.count("\n") + 1
    codes[0] = f'{head}{prototypes}\n#line {line} "{main.name}"\n{setup}{tail}'

    return "\n".join(f'#line 1 "{f.name}"\n{c}' for f, c in zip(files, codes))


def main():
    sketch = Path(sys.argv[1]).resolve() if len(sys.argv) > 1 else SKETCH
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "sketch.inc").write_text(merge(sketch))
        binary = Path(tmp) / "tests"
        # -O0: The endless loops, which wait for the watchdog, have to be kept.
        build = ["g++", "-std=c++17", "-O0", "-g", "-w", "-I", tmp, "-I", TESTS / "fakes",
                 TESTS / "test_sketch.cpp", "-o", binary]
        if subprocess.run(build).returncode:
            return 2
        return subprocess.run([binary]).returncode


if __name__ == "__main__":
    sys.exit(main())
