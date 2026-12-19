# Kernel API migration notes

Scope: the APIs this tree actually had to deal with, plus the ones that bite
next when this driver grows a real device. Each entry is *before* / *after* /
*how this tree handles it*.

The version columns are the boundary this tree is calibrated against. CI
compiles 5.10, 6.1, 6.6 and 6.12, which places at least one job on each side of
every boundary below. If your kernel sits right next to a boundary and disagrees
with the table, the compiler wins — fix `compat/kcompat.h`, leave `driver/`
alone.

---

## 1. `class_create()` — owner argument removed (6.4)

Before:

```c
cls = class_create(THIS_MODULE, "platdrv");
```

After:

```c
cls = class_create("platdrv");
```

Why it matters: the owner argument stopped being used before it stopped being
accepted, so the old form still compiled for a while and then broke. Any driver
that creates a sysfs class is affected.

This tree:

```c
/* compat/kcompat.h */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
# define kdrv_class_create(name)      class_create(name)
#else
# define kdrv_class_create(name)      class_create(THIS_MODULE, name)
#endif
```

`driver/platdrv_main.c` calls `kdrv_class_create(KDRV_NAME)` and never mentions
a version. The selected form is reported at runtime through
`/sys/class/platdrv/platdrv0/compat` as `class_create_owner_arg=0|1`, and the
boot test asserts it against `uname -r`.

---

## 2. `platform_driver::remove()` — `int` → `void` (two steps)

Before 6.3:

```c
static int foo_remove(struct platform_device *pdev)
{
	...
	return 0;
}

static struct platform_driver foo_driver = {
	.remove = foo_remove,
};
```

6.3 – 6.10: a second callback appears with the new shape, and drivers are
expected to migrate to it while `.remove` still exists:

```c
static void foo_remove(struct platform_device *pdev)
{
}

static struct platform_driver foo_driver = {
	.remove_new = foo_remove,
};
```

6.11 onward: `.remove` itself is `void` and `.remove_new` goes away again:

```c
static struct platform_driver foo_driver = {
	.remove = foo_remove,     /* now returns void */
};
```

This is the cheapest way to lose a day: the callback signature, the field name
and the required `return` statement all change, and getting one of the three
wrong is a compile error with a misleading message.

This tree:

```c
KDRV_PDEV_REMOVE_SIG(kdrv_remove)
{
	...
	KDRV_REMOVE_RETURN;
}

static struct platform_driver kdrv_driver = {
	.probe = kdrv_probe,
	KDRV_PDEV_REMOVE_ENTRY(kdrv_remove),
	...
};
```

One function body, three ABIs:

| Kernel | `KDRV_API_LEVEL` | `KDRV_PDEV_REMOVE_SIG` | entry field | `KDRV_REMOVE_RETURN` |
| --- | --- | --- | --- | --- |
| < 6.3 | 1 | `static int _fn(struct platform_device *)` | `.remove` | `return 0` |
| 6.3 – 6.10 | 2 | `static void _fn(struct platform_device *)` | `.remove_new` | `return` |
| >= 6.11 | 3 | `static void _fn(struct platform_device *)` | `.remove` | `return` |

The value is exported as `api_level=` on both the sysfs `compat` attribute and
the debugfs `compat` file.

---

## 3. The next three that will bite

Not used by this tree yet; listed because a driver that grows a real device hits
them within a release or two.

### `dbgfs_create_*()` return types

The `debugfs_create_*()` helpers stopped returning anything useful: check-then-
act on their return value is dead code in modern kernels and a warning in old
ones. Use `debugfs_create_dir()` (which still returns a dentry) for the only
check that matters, and ignore the rest.

### `gpio` → `gpiod`

`gpio_request()` / `gpio_get_value()` are gone. The descriptor API
(`devm_gpiod_get()`, `gpiod_get_value()`, `gpiod_set_value()`) replaced them
years ago and the descriptor must be requested with the correct
`GPIOD_IN`/`GPIOD_OUT_*` flag or the device tree polarity handling silently
inverts your logic.

### `probe()` and the deferred-probe contract

`probe()` returning an error no longer means "this device is broken forever" the
way it did pre-4.x; `-EPROBE_DEFER` is a scheduling request. In practice the
mistake that survives is the opposite one: swallowing `-EPROBE_DEFER` inside a
helper and returning `-ENODEV`, which turns a temporary dependency into a
permanently unbound device.

---

## 4. Rules this tree follows

1. `driver/` contains no `LINUX_VERSION_CODE` and no `#ifdef CONFIG_*` for API
   shape (feature config like `CONFIG_DEBUG_FS` is fine and lives in the
   Makefile).
2. Every shim has a stable name that reads like the modern API, so `driver/`
   looks like it was written yesterday.
3. Every shim branch is covered by a CI job that compiles on both sides of its
   boundary.
4. What a build actually selected is observable at runtime (`compat`), so a
   test can assert it instead of trusting the build.
