#!/bin/sh
# Compile and run rePly's tablet tests on a Linux host with Qt 6 dev packages
# (Debian/Ubuntu: g++ pkg-config qt6-base-dev qt6-declarative-dev libqt6svg6-dev).
# On macOS without Qt, run it inside a Linux container.
#
# Usage: packaging/vellum/run-host-tests.sh /path/to/rePly   (branch claude-tools-vellum checked out)
set -eu
REPO="${1:?Usage: $0 /path/to/rePly checkout (branch claude-tools-vellum)}"
OUT="${TMPDIR:-/tmp}/reply-host-tests"
mkdir -p "$OUT"
# Some tests load fonts relative to the working directory.
rm -rf "$OUT/fonts" && cp -r "$REPO/tablet/fonts" "$OUT/fonts"
FLAGS=$(pkg-config --cflags --libs Qt6Core Qt6Gui Qt6Svg Qt6Network)
fail=0
for t in anthropic inkcompare specks templates svgimage stream network web; do
	echo "== $t"
	# shellcheck disable=SC2086
	if c++ -std=c++17 -fPIC "$REPO/tablet/tests/$t.cpp" -o "$OUT/$t" $FLAGS 2>/dev/null; then
		(cd "$OUT" && QT_QPA_PLATFORM=offscreen timeout 60 "./$t") || fail=1
	else
		echo "compile failed: $t"
		fail=1
	fi
done
exit $fail
