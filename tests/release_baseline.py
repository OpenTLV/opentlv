"""Locate the released v0.1.0 baseline and the inventories accepted for the next release."""

import re
from pathlib import Path


BASELINES = Path(__file__).resolve().parent / "baselines"
# Released reference: behavior, layouts and CTest cases that later releases must keep.
BASELINE = BASELINES / "v0.1.0"
# Exact header and C function inventories of the current source tree.
INVENTORY = BASELINES / "v0.2.0"


def abi_functions(directory, module):
    inventory = (directory / f"{module}.h").read_text(encoding="utf-8")
    return set(re.findall(r"^OPENTLV_ABI_FUNCTION\([^,]+,\s*(\w+),", inventory, re.MULTILINE))


def header_inventory(directory):
    return set((directory / "headers.txt").read_text(encoding="utf-8").splitlines())


def check_additive():
    """Reject an inventory that drops a released header or function."""
    missing = sorted(header_inventory(BASELINE) - header_inventory(INVENTORY))
    for module in ("core", "io"):
        missing += sorted(abi_functions(BASELINE, module) - abi_functions(INVENTORY, module))
    if missing:
        raise SystemExit(f"{INVENTORY.name} inventory drops released {BASELINE.name} entries: {missing}")


def public_headers(include):
    check_additive()
    headers = {path.relative_to(include).as_posix() for path in include.rglob("*")
               if path.is_file() and path.suffix in (".h", ".hpp")}
    expected = header_inventory(INVENTORY)
    if headers != expected:
        raise SystemExit(f"{include}: missing public headers {sorted(expected - headers)}, "
                         f"unexpected {sorted(headers - expected)}")
    return sorted(headers)
