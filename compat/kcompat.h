/* SPDX-License-Identifier: GPL-2.0 */
/*
 * kcompat.h - the single place in this tree where a kernel version is allowed
 * to change what the code looks like.
 *
 * Rule of the house: driver/ contains zero version checks.  If an API moved,
 * the shim lives here and driver/ keeps calling one stable name.
 *
 * Two real, load-bearing differences are handled:
 *
 *   1. class_create()
 *   2. struct platform_driver :: remove()  (three distinct ABI shapes)
 *
 * Both are covered by the CI build matrix (5.10 / 6.1 / 6.6 / 6.12), which
 * straddles every boundary below - so the "#if" branches are exercised, not
 * merely compiled by accident.
 */
#ifndef _KDRV_KCOMPAT_H
#define _KDRV_KCOMPAT_H

#include <linux/device.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/version.h>

/*
 * --- class_create() ---------------------------------------------------------
 *
 *  < 6.4 : class_create(owner, name)
 * >= 6.4 : class_create(name)              (owner argument dropped)
 */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 4, 0)
# define KDRV_CLASS_OWNER_ARG	0
# define kdrv_class_create(name)	class_create(name)
#else
# define KDRV_CLASS_OWNER_ARG	1
# define kdrv_class_create(name)	class_create(THIS_MODULE, name)
#endif

#define kdrv_class_destroy(cls)	class_destroy(cls)

/*
 * --- platform_driver :: remove() --------------------------------------------
 *
 *  < 6.3  : int remove(struct platform_device *), bound via .remove
 *  6.3-6.10: the void-returning callback is .remove_new
 * >= 6.11 : remove() itself is void, .remove_new is gone again
 *
 * Driver code declares:
 *
 *	KDRV_PDEV_REMOVE_SIG(kdrv_remove)
 *	{
 *		...
 *		KDRV_REMOVE_RETURN;
 *	}
 *
 * and wires it up with KDRV_PDEV_REMOVE_ENTRY(kdrv_remove) inside the
 * platform_driver initialiser.
 */
#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 11, 0)
# define KDRV_API_LEVEL			3
# define KDRV_API_LEVEL_NAME		"remove-void"
# define KDRV_PDEV_REMOVE_SIG(_fn)	static void _fn(struct platform_device *pdev)
# define KDRV_PDEV_REMOVE_ENTRY(_fn)	.remove = _fn
# define KDRV_REMOVE_RETURN		return
#elif LINUX_VERSION_CODE >= KERNEL_VERSION(6, 3, 0)
# define KDRV_API_LEVEL			2
# define KDRV_API_LEVEL_NAME		"remove-new"
# define KDRV_PDEV_REMOVE_SIG(_fn)	static void _fn(struct platform_device *pdev)
# define KDRV_PDEV_REMOVE_ENTRY(_fn)	.remove_new = _fn
# define KDRV_REMOVE_RETURN		return
#else
# define KDRV_API_LEVEL			1
# define KDRV_API_LEVEL_NAME		"remove-int"
# define KDRV_PDEV_REMOVE_SIG(_fn)	static int _fn(struct platform_device *pdev)
# define KDRV_PDEV_REMOVE_ENTRY(_fn)	.remove = _fn
# define KDRV_REMOVE_RETURN		return 0
#endif

/* Reported through debugfs so the boot test can assert which branch ran. */
const char *kdrv_api_level_name(void);

#endif /* _KDRV_KCOMPAT_H */
