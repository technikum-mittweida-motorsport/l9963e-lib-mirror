#!/usr/bin/env sh
# Mutation testing with Mull (https://github.com/mull-project/mull), Ubuntu 24.04 + clang 18.
# Builds every Unity test with the Mull compiler plugin, then lets mull-runner mutate the
# library code and checks that the tests catch each mutant. Survivors = test gaps.
# Target: mutation score >= 80 % for frame/link/reg/config (see docs/testing.md).
set -eu

MULL_VERSION=0.38.0
DEB="Mull-18-${MULL_VERSION}-LLVM-18.1.3-ubuntu-amd64-24.04.deb"
if ! command -v mull-runner-18 >/dev/null 2>&1; then
    curl -sSfL -o "/tmp/${DEB}" "https://github.com/mull-project/mull/releases/download/${MULL_VERSION}/${DEB}"
    apt-get install -y -qq "/tmp/${DEB}" > /dev/null
fi

PLUGIN=$(dpkg -L "mull-18" 2>/dev/null | grep -m1 'mull-ir-frontend-18' || true)
[ -n "$PLUGIN" ] || PLUGIN=/usr/lib/mull-ir-frontend-18

cat > mull.yml <<'EOF'
mutators:
  - cxx_all
excludePaths:
  - .*test/.*
  - .*vendor/.*
timeout: 10000
EOF

mkdir -p build/mull
fail=0
for t in test/unit/test_*.c; do
    name=$(basename "$t" .c)
    clang-18 -std=c99 -O0 -g -grecord-command-line -fpass-plugin="$PLUGIN" \
        -Iinclude -Itest/vendor/unity -Itest/unit -DUNITY_INCLUDE_DOUBLE \
        "$t" test/vendor/unity/unity.c src/*.c -o "build/mull/$name"
    echo "== mutation testing: $name"
    mull-runner-18 --reporters=Elements --report-dir=build/mull --report-name="$name" \
        --allow-surviving "build/mull/$name" || fail=1
done
exit $fail
