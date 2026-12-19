/* SPDX-License-Identifier: GPL-2.0 */
/*
 * platdrv_sysfs.c - user-visible knobs.  Everything the boot test asserts on
 * lives under /sys/class/platdrv/platdrv0/.
 */

#include <linux/device.h>
#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/kstrtox.h>
#include <linux/minmax.h>
#include <linux/string.h>
#include <linux/sysfs.h>
#include <linux/version.h>

#include "kcompat.h"
#include "kdrv.h"

static struct kdrv_dev *kd_of(struct device *dev)
{
	return dev_get_drvdata(dev);
}

static ssize_t state_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	struct kdrv_dev *kd = kd_of(dev);
	bool enabled;

	mutex_lock(&kd->lock);
	enabled = kd->enabled;
	mutex_unlock(&kd->lock);

	return sysfs_emit(buf, "%d\n", enabled ? 1 : 0);
}

static ssize_t state_store(struct device *dev, struct device_attribute *attr,
			   const char *buf, size_t count)
{
	struct kdrv_dev *kd = kd_of(dev);
	bool enabled;
	int ret;

	ret = kstrtobool(buf, &enabled);
	if (ret)
		return ret;

	mutex_lock(&kd->lock);
	kd->enabled = enabled;
	if (enabled)
		kd->regs[KDRV_REG_CTRL] |= KDRV_CTRL_ENABLE;
	else
		kd->regs[KDRV_REG_CTRL] &= ~KDRV_CTRL_ENABLE;
	mutex_unlock(&kd->lock);

	return count;
}
static DEVICE_ATTR_RW(state);

static ssize_t poll_interval_ms_show(struct device *dev,
				     struct device_attribute *attr, char *buf)
{
	struct kdrv_dev *kd = kd_of(dev);
	u32 ms;

	mutex_lock(&kd->lock);
	ms = kd->poll_ms;
	mutex_unlock(&kd->lock);

	return sysfs_emit(buf, "%u\n", ms);
}

static ssize_t poll_interval_ms_store(struct device *dev,
				      struct device_attribute *attr,
				      const char *buf, size_t count)
{
	struct kdrv_dev *kd = kd_of(dev);
	u32 ms;
	int ret;

	ret = kstrtou32(buf, 0, &ms);
	if (ret)
		return ret;

	ms = max(ms, KDRV_POLL_MIN_MS);
	ms = min(ms, KDRV_POLL_MAX_MS);

	mutex_lock(&kd->lock);
	kd->poll_ms = ms;
	mutex_unlock(&kd->lock);

	kdrv_wq_reschedule(kd);

	return count;
}
static DEVICE_ATTR_RW(poll_interval_ms);

static ssize_t trigger_store(struct device *dev, struct device_attribute *attr,
			     const char *buf, size_t count)
{
	struct kdrv_dev *kd = kd_of(dev);
	unsigned int val;
	int ret;

	ret = kstrtouint(buf, 0, &val);
	if (ret)
		return ret;

	if (val)
		kdrv_wq_trigger(kd);

	return count;
}
static DEVICE_ATTR_WO(trigger);

static ssize_t stats_show(struct device *dev, struct device_attribute *attr,
			  char *buf)
{
	struct kdrv_dev *kd = kd_of(dev);
	u64 polls, errors;
	u32 ms;
	bool enabled;

	mutex_lock(&kd->lock);
	polls = kd->polls;
	errors = kd->errors;
	ms = kd->poll_ms;
	enabled = kd->enabled;
	mutex_unlock(&kd->lock);

	return sysfs_emit(buf,
			  "polls=%llu\nerrors=%llu\nenabled=%d\n"
			  "poll_interval_ms=%u\n",
			  (unsigned long long)polls,
			  (unsigned long long)errors,
			  enabled ? 1 : 0, ms);
}
static DEVICE_ATTR_RO(stats);

/*
 * Which compatibility branch this build actually took.  A boot test can read
 * this to prove the selected code path, rather than only proving that the
 * file compiled.
 */
static ssize_t compat_show(struct device *dev, struct device_attribute *attr,
			   char *buf)
{
	return sysfs_emit(buf,
			  "kernel=%u.%u.%u\n"
			  "api_level=%d\n"
			  "api_level_name=%s\n"
			  "class_create_owner_arg=%d\n",
			  (unsigned int)((LINUX_VERSION_CODE >> 16) & 0xff),
			  (unsigned int)((LINUX_VERSION_CODE >> 8) & 0xff),
			  (unsigned int)(LINUX_VERSION_CODE & 0xff),
			  KDRV_API_LEVEL, kdrv_api_level_name(),
			  KDRV_CLASS_OWNER_ARG);
}
static DEVICE_ATTR_RO(compat);

static struct attribute *kdrv_attrs[] = {
	&dev_attr_state.attr,
	&dev_attr_poll_interval_ms.attr,
	&dev_attr_trigger.attr,
	&dev_attr_stats.attr,
	&dev_attr_compat.attr,
	NULL,
};
ATTRIBUTE_GROUPS(kdrv);

int kdrv_sysfs_register(struct kdrv_dev *kd)
{
	struct device *dev;

	dev = device_create_with_groups(kd->cls, NULL, MKDEV(0, 0), kd,
					kdrv_groups, "%s", KDRV_DEV_NAME);
	if (IS_ERR(dev))
		return PTR_ERR(dev);

	kd->class_dev = dev;
	return 0;
}

void kdrv_sysfs_unregister(struct kdrv_dev *kd)
{
	if (!kd->class_dev)
		return;

	device_unregister(kd->class_dev);
	kd->class_dev = NULL;
}
