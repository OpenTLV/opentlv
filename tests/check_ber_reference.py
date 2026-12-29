"""Compare complete BER tree walks with X.690 framing expectations and OpenSSL."""

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


# Each observation is offset, wire nesting depth, header width, content count
# (or inf), and kind. Include the physical EOC only for an indefinite close.
# None means a complete structural walk must reject the input.
CASES = {
    "mixed-roots": ("30800402000000000500", [
        "0 0 2 inf cons", "2 1 2 2 prim", "6 1 2 0 eoc", "8 0 2 0 prim"]),
    "indefinite-child": ("300430800000", [
        "0 0 2 4 cons", "2 1 2 inf cons", "4 2 2 0 eoc"]),
    "definite-child": ("3080300205000000", [
        "0 0 2 inf cons", "2 1 2 2 cons", "4 2 2 0 prim", "6 1 2 0 eoc"]),
    "padded-length": ("048101aa", ["0 0 3 1 prim"]),
    "max-count-width": ("04fe" + "00" * 125 + "01aa", ["0 0 128 1 prim"]),
    "uint64-tag": ("9f81" + "ff" * 8 + "7f00", ["0 0 12 0 prim"]),
    "primitive-indefinite": ("04800000", None),
    "parent-overrun": ("30030402aa", None),
    "eoc-at-root": ("0000", None),
    "missing-eoc": ("30800500", None),
    "malformed-eoc": ("3080000100", None),
    "nonminimal-tag": ("9f1c00", None),
    "leading-zero-group": ("9f801f00", None),
}

HEADER = re.compile(r"\s*(\d+):d=(\d+)\s+hl=(\d+)\s+l=\s*(inf|\d+)\s+(prim|cons):\s*(.*)")


def openssl_walk(program, path):
    run = subprocess.run([program, "asn1parse", "-inform", "DER", "-in", str(path)],
                         capture_output=True, text=True, check=False)
    if run.returncode == 1 and "Error in encoding" in run.stdout + run.stderr:
        return None
    run.check_returncode()
    rows = []
    for line in run.stdout.splitlines():
        match = HEADER.fullmatch(line)
        if not match:
            raise ValueError(f"unrecognized asn1parse output: {line!r}")
        offset, depth, width, count, kind, value = match.groups()
        rows.append(" ".join((offset, depth, width, count, "eoc" if value.strip() == "EOC" else kind)))
    if not rows:
        raise ValueError("asn1parse returned an empty observation")
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("observer", type=Path)
    parser.add_argument("--openssl", default="openssl")
    args = parser.parse_args()
    print(subprocess.check_output([args.openssl, "version"], text=True).strip())
    failures = 0
    with tempfile.TemporaryDirectory() as work:
        path = Path(work) / "wire.ber"
        for name, (wire, expected) in CASES.items():
            path.write_bytes(bytes.fromhex(wire))
            run = subprocess.run([str(args.observer.resolve()), str(path)],
                                 capture_output=True, text=True, check=False)
            if run.returncode not in (0, 1):
                raise RuntimeError(f"observer failed on {name}: {run.returncode} {run.stderr}")
            native = None if run.returncode else run.stdout.splitlines()
            reference = openssl_walk(args.openssl, path)
            for tool, actual in (("OpenTLV", native), ("OpenSSL", reference)):
                verdict = "agree" if actual == expected else "disagree"
                observation = "reject" if actual is None else " | ".join(actual)
                print(f"{name}\t{tool}\t{verdict}\t{observation}")
            failures += native != expected
    return int(bool(failures))


if __name__ == "__main__":
    raise SystemExit(main())
