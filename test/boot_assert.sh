#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0
#
# Runs INSIDE a disposable test VM.  test/boot_test.sh is the host-side wrapper.
#
# Loads the module, drives every user-visible interface, unloads it, and fails
# on the first surprise.  Do not run this on a machine you care about.
set -uo pipefail

MOD_KO="${1:?usage: boot_assert.sh /abs/path/platdrv.ko}"
SYS=/sys/class/platdrv/platdrv0
DBG=/sys/kernel/debug/platdrv0

FAILS=0
SKIPS=0

ok()   { printf '    ok    %s\n' "$*"; }
bad()  { printf '    FAIL  %s\n' "$*"; FAILS=$((FAILS + 1)); }
skip() { printf '    skip  %s\n' "$*"; SKIPS=$((SKIPS + 1)); }

expect_eq() { # <label> <expected> <actual>
	if [ "$2" = "$3" ]; then
		ok "$1 = $3"
	else
		bad "$1: expected '$2', got '$3'"
	fi
}

read_attr() { cat "$SYS/$1" 2>/dev/null | tr -d '\n'; }

# ---------------------------------------------------------------------------
# Which compat branch *should* this kernel take?  Must mirror compat/kcompat.h
# ---------------------------------------------------------------------------
kv=$(uname -r)
major=${kv%%.*}
rest=${kv#*.}
minor=${rest%%.*}

if [ "$major" -gt 6 ] || { [ "$major" -eq 6 ] && [ "$minor" -ge 11 ]; }; then
	exp_level=3; exp_name=remove-void; exp_owner=0
elif [ "$major" -eq 6 ] && [ "$minor" -ge 4 ]; then
	exp_level=2; exp_name=remove-new; exp_owner=0
elif [ "$major" -eq 6 ] && [ "$minor" -eq 3 ]; then
	exp_level=2; exp_name=remove-new; exp_owner=1
else
	exp_level=1; exp_name=remove-int; exp_owner=1
fi

printf 'kernel %s -> expect api_level=%s (%s), owner_arg=%s\n' \
	"$kv" "$exp_level" "$exp_name" "$exp_owner"

# ---------------------------------------------------------------------------
printf '== load\n'
if ! insmod "$MOD_KO"; then
	bad "insmod $MOD_KO failed"
	exit 1
fi

for _ in $(seq 1 50); do
	[ -d "$SYS" ] && break
	sleep 0.1
done

if [ ! -d "$SYS" ]; then
	bad "$SYS never appeared"
	exit 1
fi
ok "sysfs node $SYS present"

# ---------------------------------------------------------------------------
printf '== sysfs\n'
expect_eq "state" 1 "$(read_attr state)"
expect_eq "poll_interval_ms" 1000 "$(read_attr poll_interval_ms)"

echo 0 > "$SYS/state"
expect_eq "state after writing 0" 0 "$(read_attr state)"
echo 1 > "$SYS/state"
expect_eq "state after writing 1" 1 "$(read_attr state)"

echo 20 > "$SYS/poll_interval_ms"
expect_eq "poll_interval_ms after writing 20" 20 "$(read_attr poll_interval_ms)"
echo 1 > "$SYS/poll_interval_ms"
expect_eq "poll_interval_ms clamped to min" 10 "$(read_attr poll_interval_ms)"

echo 999999 > "$SYS/poll_interval_ms"
expect_eq "poll_interval_ms clamped to max" 60000 "$(read_attr poll_interval_ms)"

echo 20 > "$SYS/poll_interval_ms"
echo 1 > "$SYS/trigger"

# ---------------------------------------------------------------------------
printf '== workqueue\n'
sleep 2
polls=$(sed -n 's/^polls=//p' "$SYS/stats" | head -n1)
if [ -n "${polls:-}" ] && [ "$polls" -ge 5 ]; then
	ok "delayed work ran ($polls polls in 2s)"
else
	bad "delayed work did not run (polls=${polls:-none})"
fi

# ---------------------------------------------------------------------------
printf '== compat branch\n'
compat=$(cat "$SYS/compat")
level=$(printf '%s\n' "$compat" | sed -n 's/^api_level=//p')
name=$(printf '%s\n' "$compat" | sed -n 's/^api_level_name=//p')
owner=$(printf '%s\n' "$compat" | sed -n 's/^class_create_owner_arg=//p')

expect_eq "api_level" "$exp_level" "$level"
expect_eq "api_level_name" "$exp_name" "$name"
expect_eq "class_create_owner_arg" "$exp_owner" "$owner"

# ---------------------------------------------------------------------------
printf '== debugfs\n'
mountpoint -q /sys/kernel/debug 2>/dev/null \
	|| mount -t debugfs debugfs /sys/kernel/debug 2>/dev/null

if [ -d "$DBG" ]; then
	nregs=$(grep -c '^reg\[' "$DBG/regs" 2>/dev/null)
	expect_eq "debugfs reg entries" 8 "$nregs"

	printf '1\n' > "$DBG/inject_error"
	sleep 1
	errs=$(sed -n 's/^errors=//p' "$DBG/stats" | head -n1)
	if [ -n "${errs:-}" ] && [ "$errs" -ge 1 ]; then
		ok "error injection consumed (errors=$errs)"
	else
		bad "inject_error had no observable effect (errors=${errs:-none})"
	fi
else
	skip "debugfs unavailable in this guest"
fi

# ---------------------------------------------------------------------------
printf '== unload\n'
if rmmod platdrv; then
	ok "rmmod succeeded"
else
	bad "rmmod failed"
fi

if [ -d "$SYS" ]; then
	bad "$SYS still present after rmmod"
else
	ok "sysfs node removed"
fi

# ---------------------------------------------------------------------------
printf '== kernel log\n'
if dmesg 2>/dev/null | grep -qE 'BUG:|Oops|general protection|Call Trace:|WARNING: CPU'; then
	bad "kernel log contains a splat:"
	dmesg | tail -n 30
else
	ok "no oops/warning in dmesg"
fi

# ---------------------------------------------------------------------------
[ "$SKIPS" -gt 0 ] && printf '\n%d check(s) skipped\n' "$SKIPS"

if [ "$FAILS" -gt 0 ]; then
	printf '\nRESULT: FAIL (%d failed)\n' "$FAILS"
	exit 1
fi

printf '\nRESULT: PASS\n'
