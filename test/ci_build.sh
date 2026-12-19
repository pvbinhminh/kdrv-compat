#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
#
# Build the module against an arbitrary kernel from kernel.org.  Used by
# .github/workflows/build-matrix.yml, useful locally too.
#
#   ./test/ci_build.sh 6.6            # newest 6.6.x release
#   ./test/ci_build.sh 6.6.54         # exact release
#   JOBS=8 ./test/ci_build.sh 5.10
#
# Env:
#   JOBS        parallelism for modules_prepare and the module build
#   KDRV_CACHE  scratch dir holding downloaded tarballs and kernel trees
set -euo pipefail

VER="${1:?usage: ci_build.sh <series like 6.6 | release like 6.6.54>}"

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
jobs="${JOBS:-$(nproc)}"
cache="${KDRV_CACHE:-$root/.ci}"
dl="$cache/dl"
base="https://cdn.kernel.org/pub/linux/kernel/v${VER%%.*}.x"

mkdir -p "$dl"

resolve_tarball() {
	local v="$1" name latest

	if [[ "$v" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]]; then
		printf '%s/linux-%s.tar.xz\n' "$base" "$v"
		return
	fi

	# A series snapshot (linux-6.6.tar.xz) exists for maintained series.
	if curl -fsIL --max-time 30 "$base/linux-$v.tar.xz" >/dev/null 2>&1; then
		printf '%s/linux-%s.tar.xz\n' "$base" "$v"
		return
	fi

	# Otherwise take the newest patchlevel in that series.
	latest=$(curl -fsSL --max-time 60 "$base/" \
		| grep -oE "linux-${v//./\\.}\.[0-9]+\.tar\.xz" \
		| sort -V | tail -n1)
	if [ -z "$latest" ]; then
		echo "no tarball found for '$v' under $base" >&2
		return 1
	fi
	printf '%s/%s\n' "$base" "$latest"
}

url="$(resolve_tarball "$VER")"
name="$(basename "$url")"
srcdir="$cache/${name%.tar.xz}"

if [ ! -s "$dl/$name" ]; then
	echo "== download $url"
	curl -fL --retry 3 --retry-delay 5 -o "$dl/$name.part" "$url"
	mv "$dl/$name.part" "$dl/$name"
else
	echo "== cached $dl/$name"
fi

if [ ! -d "$srcdir" ]; then
	echo "== extract to $srcdir"
	tar -xJf "$dl/$name" -C "$cache"
fi

if [ ! -f "$srcdir/include/config/auto.conf" ]; then
	echo "== prepare $srcdir"
	make -C "$srcdir" defconfig >/dev/null
	make -C "$srcdir" -j"$jobs" modules_prepare
fi

echo "== build"
make -C "$root" KDIR="$srcdir" KBUILD_MODPOST_WARN=1 -j"$jobs"

echo "== result"
ls -l "$root/platdrv.ko"
if command -v modinfo >/dev/null 2>&1; then
	modinfo "$root/platdrv.ko" | sed -n '1,8p'
fi
