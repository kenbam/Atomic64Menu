#!/bin/sh
# Builds and runs the host tests with address and undefined behavior checks.
set -e
cd "$(dirname "$0")/../.."
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
for test in tests/host/test_*.c; do
    name=$(basename "$test" .c)
    gcc -std=gnu17 -g -Wall -Wextra -Wno-unused-parameter -fsanitize=address,undefined -fno-sanitize-recover=all \
        -iquote tests/host/mock -iquote src -iquote src/menu -I tests/host/mock -I src/libs -o "$out/$name" "$test"
    "$out/$name"
    echo "ok $name"
done
