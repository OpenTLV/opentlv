"""Locate the released v0.1.0 baseline and the inventories accepted for the next release."""

import re
from pathlib import Path


BASELINES = Path(__file__).resolve().parent / "baselines"
# Released reference: behavior, layouts and CTest cases that later releases must keep.
BASELINE = BASELINES / "v0.1.0"
# Released header and C function inventories.
INVENTORY = BASELINES / "v0.2.0"
# Reviewed current names of the released C identifiers, one #define each.
RENAMES = INVENTORY / "renames.h"


def abi_functions(directory, module):
    return signature_names(directory / f"{module}.h")


FORMAT_SIGNATURES = BASELINES.parent / "abi" / "format-functions.inc"
BER_SIGNATURES = BASELINES.parent / "abi" / "ber-functions.inc"
DOCUMENT_SIGNATURES = BASELINES.parent / "abi" / "document-format-functions.inc"
IO_SIGNATURES = BASELINES.parent / "abi" / "format-io-functions.inc"


def signature_names(path):
    inventory = path.read_text(encoding="utf-8")
    return set(re.findall(r"^OPENTLV_ABI_FUNCTION\([^,]+,\s*(\w+),", inventory, re.MULTILINE))


def renames():
    """Map each renamed v0.1.0 C identifier to its current name."""
    text = RENAMES.read_text(encoding="utf-8")
    return dict(re.findall(r"^#define\s+(tlv_\w+|TLV_\w+)\s+(\w+)$", text, re.MULTILINE))


def header_inventory(directory):
    return set((directory / "headers.txt").read_text(encoding="utf-8").splitlines())


def check_additive():
    """Reject an inventory that drops a released header or function under its reviewed name."""
    missing = sorted(header_inventory(BASELINE) - header_inventory(INVENTORY))
    current = renames()
    for module in ("core", "io"):
        released = {current.get(name, name) for name in abi_functions(BASELINE, module)}
        missing += sorted(released - abi_functions(INVENTORY, module))
    if missing:
        raise SystemExit(f"{INVENTORY.name} inventory drops released {BASELINE.name} entries: {missing}")


# Installed dependencies of header-only wrappers, outside the public API baseline.
DETAIL_HEADERS = {"opentlv/core/detail/framing.h", "opentlv/io/detail/format_io.h",
                  "opentlv/io/detail/diagnostic_access.hpp"}


def package_headers(include):
    check_additive()
    headers = {path.relative_to(include).as_posix() for path in include.rglob("*")
               if path.is_file() and path.suffix in (".h", ".hpp")}
    expected = header_inventory(INVENTORY) | DETAIL_HEADERS | {
        "opentlv/core/format.h", "opentlv/core/format.hpp", "opentlv/core/formats/ber.h",
        "opentlv/core/formats/ber.hpp", "opentlv/io/format_io.h", "opentlv/io/format_io.hpp",
    }
    if headers != expected:
        raise SystemExit(f"{include}: missing package headers {sorted(expected - headers)}, "
                         f"unexpected {sorted(headers - expected)}")
    return sorted(headers)
