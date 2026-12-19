/* SPDX-License-Identifier: GPL-2.0 */
/*
 * platdrv_debugfs.c - internal state for people debugging the driver itself.
 * Everything here is optional: the module builds and runs with
 * CONFIG_DEBUG_FS=n (the object simply is not linked in).
 */

#include <linux/debugfs.h>
#include <linux/err.h>
#include <linux/fs.h>
#include <linux/kernel.h>
#include <linux/seq_file.h>
#include <linux/version.h>

#include "kcompat.h"
#include "kdrv.h"

static int kdrv_regs_show(struct seq_file *s, void *unused)
{
	struct kdrv_dev *kd = s->private;
	int i;

	mutex_lock(&kd->lock);
	for (i = 0; i < KDRV_NUM_REGS; i++)
		seq_printf(s, "reg[%d] = 0x%08x\n", i, kd->regs[i]);
	mutex_unlock(&kd->lock);

	return 0;
}
DEFINE_SHOW_ATTRIBUTE(kdrv_regs);

static int kdrv_stats_show(struct seq_file *s, void *unused)
{
	struct kdrv_dev *kd = s->private;
	u64 polls, errors;
	u32 ms;
	bool enabled;

	mutex_lock(&kd->lock);
	polls = kd->polls;
	errors = kd->errors;
	ms = kd->poll_ms;
	enabled = kd->enabled;
	mutex_unlock(&kd->lock);

	seq_printf(s, "polls=%llu\n", (unsigned long long)polls);
	seq_printf(s, "errors=%llu\n", (unsigned long long)errors);
	seq_printf(s, "poll_interval_ms=%u\n", ms);
	seq_printf(s, "enabled=%d\n", enabled ? 1 : 0);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(kdrv_stats);

static int kdrv_compat_show(struct seq_file *s, void *unused)
{
	seq_printf(s, "kernel=%u.%u.%u\n",
		   (unsigned int)((LINUX_VERSION_CODE >> 16) & 0xff),
		   (unsigned int)((LINUX_VERSION_CODE >> 8) & 0xff),
		   (unsigned int)(LINUX_VERSION_CODE & 0xff));
	seq_printf(s, "api_level=%d\n", KDRV_API_LEVEL);
	seq_printf(s, "api_level_name=%s\n", kdrv_api_level_name());
	seq_printf(s, "class_create_owner_arg=%d\n", KDRV_CLASS_OWNER_ARG);
	return 0;
}
DEFINE_SHOW_ATTRIBUTE(kdrv_compat);

void kdrv_debugfs_init(struct kdrv_dev *kd)
{
	struct dentry *dir;

	dir = debugfs_create_dir(KDRV_DEV_NAME, NULL);
	if (IS_ERR_OR_NULL(dir)) {
		kd->debugfs_dir = NULL;
		return;
	}

	kd->debugfs_dir = dir;

	debugfs_create_file("regs", 0444, dir, kd, &kdrv_regs_fops);
	debugfs_create_file("stats", 0444, dir, kd, &kdrv_stats_fops);
	debugfs_create_file("compat", 0444, dir, kd, &kdrv_compat_fops);
	debugfs_create_u32("inject_error", 0600, dir, &kd->inject_error);
}

void kdrv_debugfs_exit(struct kdrv_dev *kd)
{
	debugfs_remove_recursive(kd->debugfs_dir);
	kd->debugfs_dir = NULL;
}
