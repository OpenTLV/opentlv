#!/usr/bin/env bash
set -euo pipefail

prefix=$1
lock="$(dirname "$0")/../linux-native-toolchain.lock"
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT
curl --fail --show-error --silent --location --retry 3 \
    https://conda.anaconda.org/conda-forge/linux-64/micromamba-2.3.3-0.tar.bz2 \
    --output "$scratch/micromamba.tar.bz2"
printf '%s  %s\n' e7274528ceb9c20d048a428d6c22d7e02e268f8ffb762c4c365422347c8b8ba2 \
    "$scratch/micromamba.tar.bz2" | sha256sum --check --strict
tar -xjf "$scratch/micromamba.tar.bz2" -C "$scratch" bin/micromamba
MAMBA_ROOT_PREFIX="$scratch/cache" "$scratch/bin/micromamba" create --no-rc --yes \
    --prefix "$prefix" --file "$lock"
