# kdrv-compat

> A reference platform driver that keeps **building and loading** from Linux
> 5.10 through 6.12+, with every kernel-version difference isolated in one
> shim file instead of scattered `#ifdef`s.

This is not a hardware driver. It drives no registers and touches no physical
address. It exists to demonstrate one specific competence: taking a driver that
outlived several kernel API changes and keeping it alive — and proving it with
CI, not with claims.

---

## 1. What it is

- A platform driver with a virtual device registered by the module itself (no
  device tree, no ACPI, no board).
- A heap-backed "register window" so the module is safe to load anywhere.
- Sysfs, debugfs, a delayed work item, and a `remove()` path that tears
  everything down in the correct order.
- A compatibility shim (`compat/kcompat.h`) that is the only file in the tree
  allowed to test a kernel version.

## 2. Architecture

```
module_init
  |
  +-- class_create() .............. shim: owner arg dropped in 6.4
  |
  +-- platform_device_register_full()      one virtual device, id 0
  |
  +-- platform_driver_register()
        |
        +-- probe()
        |     +-- platform_get_resource(IORESOURCE_MEM)   presence check only
        |     +-- emulated register window (devm_kcalloc)
        |     +-- sysfs class device -> /sys/class/platdrv/platdrv0/
        |     +-- debugfs dir        -> /sys/kernel/debug/platdrv0/
        |     +-- delayed_work       -> polls the emulated registers
        |
        +-- remove()
              +-- stop work (cancel_delayed_work_sync)
              +-- drop debugfs
              +-- unregister class device
              +-- clear drvdata
```

| Path | Contents |
| --- | --- |
| `driver/platdrv_main.c` | probe / remove / module init / device registration |
| `driver/platdrv_sysfs.c` | user-visible knobs (`state`, `poll_interval_ms`, `trigger`, `stats`, `compat`) |
| `driver/platdrv_debugfs.c` | internal views (`regs`, `stats`, `compat`, `inject_error`) |
| `driver/platdrv_wq.c` | periodic work, start/stop/reschedule/trigger |
| `compat/kcompat.h` | **the only place a kernel version is tested** |
| `compat/kcompat.c` | reports which compat branch a build took |
| `test/ci_build.sh` | download + prepare any kernel.org tree, then build |
| `test/boot_assert.sh` | runs *inside* a VM: load, exercise, unload, assert |
| `test/boot_test.sh` | host wrapper: build + virtme-ng boot |
| `docs/api-migration.md` | the before/after of each API that moved |

## 3. What works

- Builds against 5.10, 6.1, 6.6 and 6.12 (`build-matrix.yml`).
- Loads, runs and unloads without oops on the boot-test VM.
- `state`, `poll_interval_ms` and `trigger` are writable and behave as
  documented; `poll_interval_ms` is clamped to [10, 60000].
- The delayed work actually fires (asserted, not assumed).
- `remove()` is clean: work cancelled before teardown, sysfs node gone after
  `rmmod`, no `Call Trace` in dmesg.
- Builds with `CONFIG_DEBUG_FS=n` (the debugfs object is simply not linked).
- Error injection through debugfs proves the error counter path is live.

## 4. What does not work (read this before you rely on it)

- **No hardware.** No `ioremap`, no IRQ, no DMA. Wiring this to a real device
  means adding all three.
- **No power management.** No `suspend`/`resume`, no runtime PM. A real driver
  needs both, and both are another set of API drifts.
- **One instance only.** The module registers exactly one platform device
  (`id = 0`); it is not a multi-controller driver.
- **boot-test covers one kernel, not four.** The build matrix proves compiles
  across 5.10–6.12; the VM test proves load/unload behaviour on the CI runner's
  kernel only. Testing runtime behaviour on each LTS would need four VM images.
- **x86_64 only in CI.** Nothing in the code is architecture-specific, but
  arm/arm64 is untested.
- The `compat` file reports the branch that was compiled, not a promise that
  every intermediate kernel release behaves identically near a boundary.

## 5. Build

```sh
# against the running kernel (needs its headers)
make

# against another installed kernel
make KVER=6.6.30

# against any prepared kernel tree
make KDIR=~/src/linux-6.6

make clean
```

No patch, no backport, no `#ifdef` in `driver/`.

## 6. Test

```sh
# build against a kernel.org tree (what CI does)
./test/ci_build.sh 6.6
./test/ci_build.sh 6.12

# build + boot a throwaway VM and assert the module's behaviour
sudo apt install qemu-system-x86 linux-headers-$(uname -r)
python3 -m pip install --user virtme-ng
./test/boot_test.sh
```

The guest script checks, in order: `insmod`, sysfs node appears, attribute
read/write, clamping, workqueue progress, the compat branch matches the running
kernel, debugfs views, error injection, `rmmod`, node disappears, and dmesg is
free of `BUG:` / `Oops` / `Call Trace:`. It exits non-zero on the first
failure, so a green CI run means the module was actually loaded and unloaded.

## 7. Compatibility matrix

| API | Change | Applies from | Handled in |
| --- | --- | --- | --- |
| `class_create()` | `owner` argument removed | 6.4 | `kdrv_class_create()` |
| `platform_driver::remove()` | `int` → `void`, via `.remove_new` | 6.3, then 6.11 | `KDRV_PDEV_REMOVE_SIG()` / `_ENTRY()` / `KDRV_REMOVE_RETURN` |

Three distinct ABIs are therefore compiled by the matrix:

| Kernel | `remove()` shape | Entry point | `class_create()` |
| --- | --- | --- | --- |
| 5.10, 6.1 | `int` | `.remove` | `owner, name` |
| 6.6 | `void` | `.remove_new` | `name` |
| 6.12 | `void` | `.remove` | `name` |

The boundary versions above are the ones this tree is calibrated against and
that the matrix straddles. If you are on a kernel right next to a boundary,
trust the compiler, then update `kcompat.h` — nothing else.

See `docs/api-migration.md` for the before/after of each API.

## 8. Commit order

This tree is meant to be committed in steps, so the history reads like work and
not like a single 5,000-line `init` dump:

1. `build: add out-of-tree skeleton and empty module`
2. `driver: add platform device + probe/remove skeleton`
3. `ci: build matrix for 5.10 / 6.1 / 6.6 / 6.12`
4. `compat: isolate remove() return type`
5. `driver: add sysfs attributes`
6. `driver: add delayed work for register polling`
7. `driver: add debugfs views and error injection`
8. `compat: isolate class_create() owner argument`
9. `test: add virtme boot assertions`
10. `docs: record API migration notes`

Every commit should compile. CI is the arbiter, not the author's memory.

## License

GPL-2.0. Kernel modules are derivative works of the kernel; there is no
permissive-license option here.
