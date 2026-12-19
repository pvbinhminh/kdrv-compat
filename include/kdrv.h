/* SPDX-License-Identifier: GPL-2.0 */
/*
 * kdrv-compat: a small out-of-tree platform driver whose only real purpose is
 * to stay building *and* loading across a wide range of Linux kernel versions.
 *
 * It drives no hardware.  The "register window" is a heap array so the module
 * can be loaded anywhere (CI guests, laptops, containers with a host kernel)
 * without touching a physical address.
 */
#ifndef _KDRV_COMPAT_H
#define _KDRV_COMPAT_H

#include <linux/atomic.h>
#include <linux/bitops.h>
#include <linux/device.h>
#include <linux/mutex.h>
#include <linux/platform_device.h>
#include <linux/types.h>
#include <linux/workqueue.h>

#define KDRV_NAME		"platdrv"
#define KDRV_DEV_NAME		KDRV_NAME "0"
#define KDRV_MODULE_VERSION	"1.0.0"

/* Emulated register window. */
#define KDRV_NUM_REGS		8
#define KDRV_REG_STATUS		0
#define KDRV_REG_CTRL		1
#define KDRV_REG_COUNTER	2

#define KDRV_STATUS_HEARTBEAT	BIT(0)
#define KDRV_CTRL_ENABLE	BIT(0)

/* Poll interval bounds (ms). */
#define KDRV_POLL_MIN_MS	10U
#define KDRV_POLL_MAX_MS	60000U
#define KDRV_POLL_DEF_MS	1000U

struct dentry;

struct kdrv_dev {
	struct device		*dev;
	struct platform_device	*pdev;
	struct class		*cls;
	struct device		*class_dev;

	/* Protects the register window, the counters and poll_ms. */
	struct mutex		lock;
	u32			*regs;
	u32			poll_ms;
	u64			polls;
	u64			errors;
	bool			enabled;
	u32			inject_error;	/* writable through debugfs */

	struct delayed_work	poll_work;
	atomic_t		running;

	struct dentry		*debugfs_dir;
};

/* platdrv_sysfs.c */
int kdrv_sysfs_register(struct kdrv_dev *kd);
void kdrv_sysfs_unregister(struct kdrv_dev *kd);

/* platdrv_wq.c */
void kdrv_wq_start(struct kdrv_dev *kd);
void kdrv_wq_stop(struct kdrv_dev *kd);
void kdrv_wq_reschedule(struct kdrv_dev *kd);
void kdrv_wq_trigger(struct kdrv_dev *kd);
void kdrv_poll_work(struct work_struct *work);

/* platdrv_debugfs.c */
#if IS_ENABLED(CONFIG_DEBUG_FS)
void kdrv_debugfs_init(struct kdrv_dev *kd);
void kdrv_debugfs_exit(struct kdrv_dev *kd);
#else
static inline void kdrv_debugfs_init(struct kdrv_dev *kd) { }
static inline void kdrv_debugfs_exit(struct kdrv_dev *kd) { }
#endif

#endif /* _KDRV_COMPAT_H */
