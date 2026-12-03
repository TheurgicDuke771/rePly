#!/bin/sh
# Compile and run all of rePly's tablet tests on a Linux host with Qt 6 dev packages
# (Debian/Ubuntu: g++ pkg-config qt6-base-dev qt6-declarative-dev libqt6svg6-dev python3 nodejs).
# On macOS without Qt, run it inside a Linux container (see README.md, "Updating the Claude code").
#
# Usage: packaging/vellum/run-host-tests.sh /path/to/rePly
# Runs: every tablet/tests/*.cpp, config-model.py (builds the config-model helper) and append.cjs.
# Work files go to $TMPDIR (default /tmp); the checkout is not modified.
set -u
REPO="${1:?Usage: $0 /path/to/rePly checkout}"
WORK="${TMPDIR:-/tmp}/reply-host-tests"
rm -rf "$WORK" && mkdir -p "$WORK/build-host"
# Some tests load fonts relative to the working directory.
cp -r "$REPO/tablet/fonts" "$WORK/fonts"
FLAGS=$(pkg-config --cflags --libs Qt6Core Qt6Gui Qt6Svg Qt6Network)
pass=0; fail=0
ok()  { echo "PASS $1"; pass=$((pass+1)); }
bad() { echo "FAIL $1"; fail=$((fail+1)); }
for f in "$REPO"/tablet/tests/*.cpp; do
	t=$(basename "$f" .cpp)
	# shellcheck disable=SC2086
	if c++ -std=c++17 -fPIC "$f" -o "$WORK/$t" $FLAGS 2>"$WORK/$t.log"; then
		if (cd "$WORK" && QT_QPA_PLATFORM=offscreen timeout 120 "./$t" >"$WORK/$t.out" 2>&1); then ok "$t"; else bad "$t (run)"; tail -n 5 "$WORK/$t.out"; fi
	else bad "$t (compile)"; grep -m3 error "$WORK/$t.log"; fi
done
# config-model.py drives the real helper binary from a build-host/ folder.
# shellcheck disable=SC2046
if c++ -std=c++17 -fPIC "$REPO/tablet/src/config-model.cpp" -o "$WORK/build-host/config-model" $(pkg-config --cflags --libs Qt6Core) 2>"$WORK/config-model.log" \
	&& (cd "$WORK" && python3 -I "$REPO/tablet/tests/config-model.py" >"$WORK/config-model.out" 2>&1); then ok config-model.py; else bad config-model.py; tail -n 5 "$WORK/config-model.out" 2>/dev/null; fi
if command -v node >/dev/null 2>&1; then
	if (cd "$REPO/tablet/tests" && node append.cjs >"$WORK/append.out" 2>&1); then ok append.cjs; else bad append.cjs; tail -n 5 "$WORK/append.out"; fi
else echo "SKIP append.cjs (node not installed)"; fi
echo "pass=$pass fail=$fail"
[ "$fail" -eq 0 ]
