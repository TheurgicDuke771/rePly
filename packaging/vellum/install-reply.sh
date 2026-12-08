#!/bin/sh
# Install or upgrade rePly on a reMarkable Paper Pro from this repo's GitHub releases.
# Runs on the tablet (over SSH). The apk is built and signed by .github/workflows/tablet-apk.yml.
#
#   wget -qO- https://github.com/TheurgicDuke771/rePly/releases/latest/download/install-reply.sh | sh
#   ... | sh -s -- reply-0.1.0_beta1-r19      # a specific release tag
#   ... | sh -s -- --no-restart               # install, but do not restart the UI yet
#
# REPLY_REPO=owner/repo overrides the repository.
set -eu

repo="${REPLY_REPO:-TheurgicDuke771/rePly}"
keys=/home/root/.vellum/etc/apk/keys
tag=latest
restart=1
for arg in "$@"; do
    case "$arg" in
        --no-restart) restart=0 ;;
        -*) echo "Unknown option: $arg" >&2; exit 2 ;;
        *) tag="$arg" ;;
    esac
done

[ "$(uname -m)" = aarch64 ] || { echo "Run this on the tablet." >&2; exit 1; }
command -v vellum >/dev/null 2>&1 || { echo "vellum is not installed." >&2; exit 1; }
if [ ! -f "$keys/reply-ci.rsa.pub" ]; then
    echo "The tablet does not trust the rePly CI signing key yet. Check the key, then install it once:" >&2
    echo "  wget -O $keys/reply-ci.rsa.pub https://github.com/$repo/raw/main/packaging/vellum/reply-ci.rsa.pub" >&2
    exit 1
fi

if [ "$tag" = latest ]; then
    url="https://github.com/$repo/releases/latest/download/reply-aarch64.apk"
else
    url="https://github.com/$repo/releases/download/$tag/reply-aarch64.apk"
fi
first=0
vellum info reply >/dev/null 2>&1 || first=1

tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
echo "Downloading $url"
wget -q -O "$tmp/reply-aarch64.apk" "$url"
# vellum verifies the package signature against the trusted keys.
vellum add "$tmp/reply-aarch64.apk"

if [ "$first" = 1 ]; then
    echo "First install: run reply-config, then /home/root/xovi/rebuild_hashtable and /home/root/xovi/start."
elif [ "$restart" = 1 ]; then
    echo "Restarting the UI to load the new version..."
    /home/root/xovi/start
else
    echo "Installed. Restart the UI to load it: /home/root/xovi/start"
fi
