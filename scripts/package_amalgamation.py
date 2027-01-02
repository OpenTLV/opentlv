"""Package the full static composition from a clean candidate source tree."""

import gzip
import io
import subprocess
import tarfile


MANIFEST = "opentlv-amalgamation.json"
GENERATED = ("opentlv.h", "opentlv.c", "opentlv.hpp", MANIFEST)


def distribution_files(source, work, commit):
    build = work / "build"
    prefix = work / "install"
    subprocess.run(["cmake", "-S", source, "-B", build, "-DCMAKE_BUILD_TYPE=Release",
                    "-DBUILD_SHARED_LIBS=OFF", "-DCMAKE_INSTALL_DATADIR=share",
                    f"-DOPENTLV_AMALGAMATION_REVISION={commit}"], check=True)
    subprocess.run(["cmake", "--build", build, "--config", "Release",
                    "--target", "opentlv_amalgamation"], check=True)
    subprocess.run(["cmake", "--install", build, "--config", "Release",
                    "--component", "amalgamation", "--prefix", prefix], check=True)
    installed = prefix / "share/OpenTLV/amalgamation"
    files = {name: (installed / name).read_bytes() for name in GENERATED}
    files["LICENSE"] = (installed / "LICENSE").read_bytes().replace(b"\r\n", b"\n")
    files["README.md"] = (source / "docs/amalgamation.md").read_bytes().replace(b"\r\n", b"\n")
    for extension, header in (("c", "h"), ("cpp", "hpp")):
        name = f"examples/write.{extension}"
        data = (source / name).read_bytes().replace(b"\r\n", b"\n")
        include = f"#include <opentlv/tlv.{header}>".encode("ascii")
        if data.count(include) != 1:
            raise ValueError(f"{name}: expected one modular umbrella include")
        files[name] = data.replace(include, f'#include "opentlv.{header}"'.encode("ascii"))
    return files


def write_archive(archive, files, commit):
    root = archive.name[:-len(".tar.gz")]
    with archive.open("wb") as raw, gzip.GzipFile(
        filename="", fileobj=raw, mode="wb", compresslevel=9, mtime=0,
    ) as compressed, tarfile.open(fileobj=compressed, mode="w|", format=tarfile.PAX_FORMAT,
                                  pax_headers={"comment": commit}) as package:
        for name, data in sorted(files.items()):
            member = tarfile.TarInfo(f"{root}/{name}")
            member.mode = 0o644
            member.size = len(data)
            package.addfile(member, io.BytesIO(data))
