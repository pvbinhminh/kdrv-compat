#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
#
# Host side of the boot test: build against the running kernel, then boot a
# throwaway VM with virtme-ng and run test/boot_assert.sh inside it.
#
# Requires:
#   linux-headers for the running kernel, qemu-system-x86, virtme-ng
#     sudo apt install linux-headers-$(uname -r) qemu-system-x86
#     python3 -m pip install --user virtme-ng
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
ko="$root/platdrv.ko"

echo "== build against $(uname -r)"
make -C "$root" -j"$(nproc)"

if ! command -v vng >/dev/null 2>&1; then
	echo "virtme-ng not found.  python3 -m pip install --user virtme-ng" >&2
	exit 1
fi

if [ ! -d "/lib/modules/$(uname -r)/build" ]; then
	echo "no headers for $(uname -r).  sudo apt install linux-headers-$(uname -r)" >&2
	exit 1
fi

echo "== boot test"
exec vng --user root --verbose \
	--run "bash '$root/test/boot_assert.sh' '$ko'"
