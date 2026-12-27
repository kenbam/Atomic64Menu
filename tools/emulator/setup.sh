#!/bin/bash
# Gets gopher64 at a fixed commit, adds the test rig, and builds it without network access.
set -e
here=$(cd "$(dirname "$0")" && pwd)
rig=${RIG_HOME:-$HOME/n64}
commit=d6c41d5bef0940e305eab866632537957a4ecdec    # v1.2.4
mkdir -p "$rig"
[ -d "$rig/gopher64" ] || git clone --no-checkout https://github.com/gopher64/gopher64 "$rig/gopher64"
cd "$rig/gopher64"
git checkout -q --force "$commit"
git submodule update --init --recursive
git apply "$here/gopher64.patch"
cp "$here/testrig.rs" "$here/rdpcheck.rs" src/
cargo fetch --locked
"$here/jail.sh" cargo build --release --locked --offline --no-default-features
