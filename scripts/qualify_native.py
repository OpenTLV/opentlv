"""Run independent C99 and C++17 consumers against downloaded native archives."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile

import native_package_contract as contract


def run_consumer(prefix, work, target, linkage, language):
    system, arch = target["os"], target["arch"]
    options = ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"]
    if system == "windows":
        options = ["-A", "Win32" if arch == "x86" else "x64"]
    if system == "macos":
        options += ["-DCMAKE_OSX_ARCHITECTURES=arm64", "-DCMAKE_OSX_DEPLOYMENT_TARGET=11.0"]
    subprocess.run(["cmake", "-S", contract.ROOT / "tests/native_imports", "-B", work, *options,
                    f"-DPACKAGE_PREFIX={prefix.as_posix()}", f"-DLINKAGE={linkage}",
                    "-DBUILD_NATIVE_CONSUMER=ON", f"-DCONSUMER_LANGUAGE={language}",
                    "-DCMAKE_FIND_USE_PACKAGE_REGISTRY=OFF", "-DCMAKE_FIND_USE_SYSTEM_PACKAGE_REGISTRY=OFF",
                    f"-DCMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE={work.as_posix()}"], check=True)
    subprocess.run(["cmake", "--build", work, "--config", "Release"], check=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("DYLD_", "LD_"))}
    if system == "windows" and linkage == "shared":
        env["PATH"] = str(prefix / "bin") + os.pathsep + env["PATH"]
    exe = work / ("consumer.exe" if system == "windows" else "consumer")
    output = subprocess.check_output([exe], cwd=work, env=env, encoding="utf-8").splitlines()
    document = "01 01 AA 02 00" if language == "C" else "01 01 AA 01 01 CC 02 00"
    bits = 32 if arch == "x86" else 64
    if output[:3] != ["12 34 00 03 AA BB CC", document, f"pointer-bits {bits}"]:
        raise ValueError(f"{exe}: unexpected smoke results: {output[:3]}")
    if system == "linux" and "glibc 2.28" not in output:
        raise ValueError(f"{exe}: qualification requires execution with glibc 2.28")
    images = [Path(row[6:]) for row in output if row.startswith("image ")]
    if not images:
        raise ValueError(f"{exe}: no loaded image evidence")
    runtime = {}
    if system == "windows":
        crt, = [path for path in images if path.name.lower() == "vcruntime140.dll"]
        version = subprocess.check_output(
            ["powershell", "-NoProfile", "-Command",
             "(Get-Item -LiteralPath $env:QUALIFIED_CRT).VersionInfo.FileVersionRaw.ToString()"],
            env={**env, "QUALIFIED_CRT": str(crt)}, text=True).strip()
        if tuple(map(int, version.split("."))) < tuple(map(int, target["redist_min"].split("."))):
            raise ValueError(f"{crt} {version} is below {target['redist_min']}")
        runtime = {"vcruntime": version}
    elif system == "macos":
        version = platform.mac_ver()[0]
        if version.split(".")[0] != "15":
            raise ValueError(f"{exe}: qualification requires the macOS 15 runtime, found {version}")
        runtime = {"macos": version, "deployment_target": target["deployment_target"]}
    else:
        runtime = {"glibc": "2.28"}
    loaded = {path.resolve() for path in images if path.name.lower().startswith(("libopentlv_", "opentlv_"))}
    dirname, pattern = {"windows": ("bin", "opentlv_{}.dll"), "linux": ("lib", "libopentlv_{}.so"),
                        "macos": ("lib", "libopentlv_{}.dylib")}[system]
    expected = {(prefix / dirname / pattern.format(module)).resolve(strict=True)
                for module in contract.MODULES} if linkage == "shared" else set()
    if loaded != expected:
        raise ValueError(f"{exe}: loaded OpenTLV images {loaded}, expected {expected}")
    print(f"PASS {system}-{arch}-{linkage} {language}: {output}", flush=True)
    return dict(language=language, exit_code=0, pointer_bits=bits, stdout=output,
                runtime=runtime, prefix=str(prefix), loaded=sorted(map(str, loaded)))


def qualify(directory, revision, target, report):
    system, arch = target.split("-")
    host = platform.machine().lower()
    expected_host = {"arm64": {"arm64", "aarch64"}, "x64": {"amd64", "x86_64"},
                     "x86": {"x86", "amd64", "x86_64"}}[arch]
    if platform.system() != {"windows": "Windows", "linux": "Linux", "macos": "Darwin"}[system] or host not in expected_host:
        raise ValueError(f"{target} requires native execution, found {platform.system()} {host}")
    results = {}
    for name, root, (os_name, cpu, linkage) in contract.packages():
        if (os_name, cpu) != (system, arch):
            continue
        archive = directory / name
        manifest = contract.verify(archive, revision)
        with tempfile.TemporaryDirectory() as temp:
            scratch = Path(temp).resolve()
            unpacked = scratch / "unpacked"
            shutil.unpack_archive(archive, unpacked)
            prefix = scratch / "relocated packages" / root
            prefix.parent.mkdir()
            (unpacked / root).rename(prefix)
            results[name] = dict(sha256=hashlib.sha256(archive.read_bytes()).hexdigest(),
                                 consumers=[run_consumer(prefix, scratch / lang, manifest["target"], linkage, lang)
                                            for lang in ("C", "CXX")])
    if len(results) != 2:
        raise ValueError(f"expected two archives for {target}")
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(json.dumps(dict(source_sha=revision, target=target, machine=host,
                                      runtime=platform.platform(), archives=results), indent=2) + "\n",
                      encoding="utf-8")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archives", type=Path, required=True)
    parser.add_argument("--target", choices=sorted({f"{os_name}-{arch}" for _, _, (os_name, arch, _) in contract.packages()}),
                        required=True)
    parser.add_argument("--source-sha", required=True)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    qualify(args.archives, args.source_sha, args.target, args.report)
