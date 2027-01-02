# OpenTLV release artifacts

## Artifact matrix for the v0.4.0 candidate

| Distribution | Filename | Contents | Target |
| --- | --- | --- | --- |
| Source | `opentlv-0.4.0-source.tar.gz` | Modular libraries, CMake project, examples, tests, documentation and MIT license | All [tested compiler and architecture combinations](testing.md#compiler-and-architecture-matrix) |
| Full amalgamation | `opentlv-0.4.0-amalgamation.tar.gz` | C99 implementation, C and C++17 headers, composition manifest, license, examples and compile instructions | [Standalone GCC, Clang and MSVC consumers](amalgamation.md) |

The release also carries `SHA256SUMS`, which lists all twelve archives'
SHA-256 digests in `sha256sum` format, and has build provenance
attestations covering all twelve archives. [Verify a downloaded release](#verify-a-downloaded-release)
before building it. The **Source code** archives that GitHub adds to every
Release are not release artifacts and are not covered by these checks.

The [native package contract](native-packages.md) defines ten additional
static and shared archives. The [Windows builder](native-packages.md#build-the-windows-zips)
produces four candidate ZIPs and the [Linux builder](native-packages.md#build-the-linux-archives)
produces four candidate tarballs. The [macOS builder](native-packages.md#build-the-macos-archives)
produces two Apple Silicon candidate tarballs. Full CI tests these ten native archives
on five targets. [Choose and use a native package](native-packages.md#use-a-downloaded-package).

From the modular source distribution, build static or shared libraries using CMake
3.15 or newer and a C99 compiler. The default build works offline. Extract
the source archive, change to `opentlv-0.4.0/` and follow the
[build and install instructions](../README.md#build-and-install).

The archive contains the commit's tracked files, including `include/opentlv/`,
`src/core/`, `src/io/`, `src/document/`, the root `LICENSE` with its copyright notice, and
the root `CMakeLists.txt` declaring the package version. It also includes
the changelog, benchmarks and contributor tooling. The installed CMake
package exports `OpenTLV::core`, `OpenTLV::io`, `OpenTLV::format_io`,
`OpenTLV::document` and `OpenTLV::ber`.

## Build the archive

In a clean checkout of the candidate, use Git and Python 3.8 or newer to package
the reviewed commit. The following Bash commands build the source archive,
list its contents and print the commit ID stored in its tar header.

```bash
candidate=$(git rev-parse HEAD)
version=0.4.0
output=build/release/dist
python3 -B scripts/package_source.py --ref "$candidate" --version "$version" --output-dir "$output"
archive="$output/opentlv-$version-source.tar.gz"
tar -tzf "$archive"
gzip -dc "$archive" | git get-tar-commit-id
```

The default version comes from the candidate's CMake project. Pass the full
prerelease version when building or checking a release candidate. Its numeric version
must match CMake. The filename and root preserve any
SemVer prerelease or build identifiers. The ten native filenames use the numeric
CMake version from their manifest. For a prerelease, select the assets on that
specific tag and verify the source SHA and digest. Compare the printed commit ID with
the full candidate SHA recorded for the [Full CI run](quality.md#full-ci-and-release-evidence).

## Verify the archive

Use the release check on the same candidate with Git, Python, CMake, CTest,
C99 and C++17 compilers, and the symbol inspection tools used by the
[package checks](architecture.md#verification).

```bash
python3 -B tests/check_release_artifact.py build/release/verified --ref "$candidate" --version "$version"
```

The check builds both archives in two clean checkouts, compares their bytes
and checks the archive name, root, commit metadata, file inventory and
contents against the candidate, including the license. It extracts the source
and runs the static and shared package checks with symbol inspection. Those
checks build and run C99 and C++17 consumers and the documented examples.
It also regenerates the full static composition from the verified source,
compares every packaged file, checks module closure and each normalized
input digest, then compiles and runs the extracted standalone examples.
On success it writes both archives and `SHA256SUMS` to `build/release/verified/`.
Check that directory with the following command.

```bash
python3 -B scripts/release_assets.py verify-source --dir build/release/verified --sha "$candidate" --version "$version"
```

It requires one `SHA256SUMS` line per archive, recomputes both digests,
and checks each embedded commit ID and versioned root. Full CI runs
the same check and uploads all three files in the Actions artifact
`fixed-tlv-source`. The [Release workflow](governance.md#release-automation)
supplies the full requested version. Direct Fixed TLV runs use the default
CMake version.

Git supplies the committed file bytes, executable bits and commit timestamp.
Use clean checkouts with no local `.git/info/attributes` overrides. The
gzip header uses time zero and omits the output filename. With the same
commit, release version and packaging toolchain, clean checkouts at different
paths produce identical archive bytes. Git, Python or zlib version changes
can affect the compressed bytes. The amalgamation archive uses sorted member
names, fixed file modes, zero timestamps and LF text. Compiled library bytes
depend on the consumer's build toolchain.

## Checksums and provenance

Full CI qualifies the archives and their `SHA256SUMS` in the same Release
workflow run as the candidate's other checks. Publication uses those exact
bytes and does not rebuild them. A manual or weekly Full run on the same
commit cannot supply them.

1. Full selects the producer artifacts and five qualification reports by ID.
   Each report identifies the source SHA, archive digest, host, runtime, two
   exit statuses and loaded module paths per archive. Full checks all twenty
   results before copying the verified archives into `qualified-release-<attempt>`
   and writing its twelve-line checksum file. A separate `attest` job downloads
   this bundle by ID, repeats the
   `release_assets.py verify` check for the dispatch SHA, and records a
   [GitHub build provenance attestation](https://docs.github.com/en/actions/concepts/security/artifact-attestations)
   for all twelve archives. The attestation is signed through Sigstore and binds
   the archive digest to the repository, the `release.yml` workflow on
   `refs/heads/main`, the candidate commit and the run.
2. Staging downloads the exact qualified bundle ID selected by the Full gate.
   The shared publisher verifies the signed annotated tag and identifies the
   release by its numeric ID. Staging uploads missing assets to that draft,
   reads all thirteen files back by asset ID and compares their bytes with Full.
3. On a fresh runner with read-only permissions, the consumer job checks the
   downloaded archive against the candidate Git tree, then builds and runs
   the static and shared package consumers from the extracted source. It
   checks the standalone archive against that source and runs its examples.
4. Finalization rechecks the signed tag object, release ID, title, notes,
   flags, asset inventory and SHA-256 digests before publishing the draft.
   A matching published release passes verification without a write. Missing,
   unexpected, incomplete or conflicting assets on a published release fail
   verification.

## Verify a downloaded release

After publication, download all twelve archives and `SHA256SUMS` from the GitHub Release into an empty
directory. The following Bash commands need only `sha256sum`, `gzip`, Git,
GnuPG and `curl`. On macOS, use `shasum -a 256 --check SHA256SUMS`. Run
this and the later blocks in one Bash session.

```bash
set -o pipefail
version=0.4.0
archive="opentlv-$version-source.tar.gz"
standalone="opentlv-$version-amalgamation.tar.gz"
sha256sum --check --strict SHA256SUMS
export GNUPGHOME="$(mktemp -d)"
curl --fail --silent --show-error --location \
  https://raw.githubusercontent.com/OpenTLV/opentlv/main/docs/release-signing-key.asc |
  gpg --batch --import
git init --quiet tag-check
git -C tag-check fetch --quiet --depth=1 https://github.com/OpenTLV/opentlv.git \
  "refs/tags/v$version:refs/tags/v$version"
git -C tag-check verify-tag --raw "v$version" 2>&1 |
  grep -F "[GNUPG:] VALIDSIG 49D8C15C82037347080054D15354E92EB8287A98 "
commit=$(git -C tag-check rev-parse "v$version^{commit}")
test "$(gzip -dc "$archive" | git get-tar-commit-id)" = "$commit"
test "$(gzip -dc "$standalone" | git get-tar-commit-id)" = "$commit"
```

On Windows, run the commands in Git Bash from Git for Windows. Git passes
`GNUPGHOME` to `gpg` as a Windows path that the bundled `gpg` cannot read,
so `git verify-tag` reports `NO_PUBKEY` and the check fails. Replace the
`verify-tag` command with the following lines, which give `gpg` the key
directory in its own path form.

```bash
printf '#!/bin/sh\nexec gpg --homedir "%s" "$@"\n' "$GNUPGHOME" > "$GNUPGHOME/gpg-wrapper.sh"
git -C tag-check -c gpg.program="$(cygpath -m "$GNUPGHOME/gpg-wrapper.sh")" verify-tag --raw "v$version" 2>&1 |
  grep -F "[GNUPG:] VALIDSIG 49D8C15C82037347080054D15354E92EB8287A98 "
```

Each command must succeed. With `pipefail`, a pipeline fails when any of
its commands fails. A `grep` match alone cannot hide a failed download,
import or `git verify-tag`, for example when the signing key has expired.
The checksum detects a damaged or altered download. The signed tag
identifies the reviewed commit, and the archive's embedded commit ID must
match it. To confirm that the archive contents
match the tagged source, rebuild both distributions from the tag using the
toolchain in [Verify the archive](#verify-the-archive) and compare the uncompressed tar streams.

```bash
git -C tag-check checkout --quiet "v$version"
python3 -B tag-check/tests/check_release_artifact.py rebuilt --ref "v$version" --version "$version"
cmp <(gzip -dc "$archive") <(gzip -dc "rebuilt/$archive")
cmp <(gzip -dc "$standalone") <(gzip -dc "rebuilt/$standalone")
```

With the [GitHub CLI](https://cli.github.com/), you can also check the
provenance attestation. Repeat the command for each tarball and ZIP. This step is optional.

```bash
gh attestation verify "$archive" --repo OpenTLV/opentlv \
  --signer-workflow OpenTLV/opentlv/.github/workflows/release.yml \
  --source-ref refs/heads/main --source-digest "$commit" --deny-self-hosted-runners
```

Without the GitHub CLI, use [sigstore-python](https://github.com/sigstore/sigstore-python)
with Python 3.11 or newer. The commands download the attestation for the
archive's digest from the GitHub API, install the verifier in a virtual
environment and check the Sigstore signature. They also check that the
certificate names the `release.yml` workflow on `refs/heads/main`, a
`workflow_dispatch` run for the tagged commit, and that the attestation
covers the downloaded archive. On Windows, use `sigstore-venv/Scripts/python`.

```bash
digest=$(sha256sum "$archive" | cut -d ' ' -f 1)
curl --fail --silent --show-error --location -H "Accept: application/vnd.github+json" \
  "https://api.github.com/repos/OpenTLV/opentlv/attestations/sha256:$digest" |
  python3 -c 'import json, sys; json.dump(json.load(sys.stdin)["attestations"][0]["bundle"], sys.stdout)' \
  > "$archive.sigstore.json"
python3 -m venv sigstore-venv
sigstore-venv/bin/python -m pip install --quiet sigstore==4.6.0
sigstore-venv/bin/python -m sigstore verify github --bundle "$archive.sigstore.json" \
  --cert-identity https://github.com/OpenTLV/opentlv/.github/workflows/release.yml@refs/heads/main \
  --repository OpenTLV/opentlv --ref refs/heads/main --sha "$commit" \
  --trigger workflow_dispatch "$archive"
```

Unlike `--deny-self-hosted-runners`, this check does not inspect the
runner type. The certificate records it in the Runner Environment
extension, which is `github-hosted` for the release workflow.

## Trust model

The release signing key is the root of trust for the source. Its
fingerprint is `49D8C15C82037347080054D15354E92EB8287A98` and its public key
is [release-signing-key.asc](release-signing-key.asc). Compare the
fingerprint with this page on protected `main`, not with files inside the
release being checked. Only the signing step of the staging job
can use the private key, in the protected `release` environment. Tag
rulesets allow only the release App to create `v*` tags and block updates
and deletions of all tags. See [governance](governance.md#configure-the-publisher).

GitHub's immutable releases setting locks the attached assets and associated
tag when a new release is published. Draft staging provides the opportunity
to verify the complete distribution first. The tag rulesets also protect
the signed tag during the interval before publication. The administrator's
[rollout record](governance.md#immutable-release-rollout) tracks the setting
and hosted verification. [GitHub immutable releases](https://docs.github.com/en/code-security/concepts/supply-chain-security/immutable-releases)

`SHA256SUMS` is not signed. It detects transfer errors and changes to the
archive alone. An attacker who can replace all release assets can also
replace the checksum. The embedded commit ID check alone does not stop such
an attacker, because a tar header can be forged. Rebuilding the archive
from the signed tag, or verifying the provenance attestation, binds the
archive contents to the reviewed source. The attestation additionally
depends on GitHub's OIDC issuer and the public Sigstore instance.
