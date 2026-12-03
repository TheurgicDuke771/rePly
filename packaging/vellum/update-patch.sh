#!/bin/sh
# Regenerate reply/claude-tools.patch from the Claude source changes.
#
# The vellum package builds upstream rePly at a pinned commit and applies this
# patch on top. The source of truth for the Claude changes is the
# `claude-tools-vellum` branch. Run this from anywhere inside a rePly checkout
# that has that branch, after changing it:
#
#   packaging/vellum/update-patch.sh [branch]      # default: claude-tools-vellum
#
# Then bump pkgrel in reply/VELBUILD and refresh the checksums (see README.md).
set -eu
cd "$(git rev-parse --show-toplevel)"
BASE=4851e8d6c9e400957f3afa94070a2d000783971e # must equal _commit in reply/VELBUILD
BRANCH="${1:-claude-tools-vellum}"
git diff "$BASE" "$BRANCH" -- tablet/src tablet/tests tablet/reply.qmd tablet/reply.xovi tablet/reply.map tablet/icons > packaging/vellum/reply/claude-tools.patch
echo "Wrote packaging/vellum/reply/claude-tools.patch from $BRANCH ($(grep -c '^diff --git' packaging/vellum/reply/claude-tools.patch) files)"
echo "Next: bump pkgrel in packaging/vellum/reply/VELBUILD, then run update-checksums.sh in the vellum checkout."
