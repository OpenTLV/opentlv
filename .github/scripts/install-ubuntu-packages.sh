#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Marek Cingel

set -euo pipefail

# These CI tools all come from Ubuntu. Keep third-party runner feeds out of
# both the index refresh and the package resolver.
sources="$RUNNER_TEMP/opentlv-noble.list"
cat > "$sources" <<'EOF'
deb [signed-by=/usr/share/keyrings/ubuntu-archive-keyring.gpg] https://archive.ubuntu.com/ubuntu noble main universe
deb [signed-by=/usr/share/keyrings/ubuntu-archive-keyring.gpg] https://archive.ubuntu.com/ubuntu noble-updates main universe
deb [signed-by=/usr/share/keyrings/ubuntu-archive-keyring.gpg] https://security.ubuntu.com/ubuntu noble-security main universe
EOF

options=(-o "Dir::Etc::sourcelist=$sources" -o Dir::Etc::sourceparts=-)
sudo apt-get "${options[@]}" update --error-on=any -qq
sudo apt-get "${options[@]}" install -y --no-install-recommends "$@"
