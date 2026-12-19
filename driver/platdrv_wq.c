/* SPDX-License-Identifier: GPL-2.0 */
/*
 * platdrv_wq.c - periodic work.  A real driver would poll or service an
 * interrupt-coalescing queue here; this one just advances the emulated
 * registers so there is something observable to assert on.
 */

#include <linux/delay.h>
#include <linux/jiffies.h>
#include <linux/kernel.h>
#include <linux/workqueue.h>

#include "kdrv.h"

void kdrv_poll_work(struct work_struct *work)
{
	struct kdrv_dev *kd = container_of(to_delayed_work(work),
					   struct kdrv_dev, poll_work);
	u32 next_ms;
	bool reported = false;

	if (!atomic_read(&kd->running))
		return;

	mutex_lock(&kd->lock);

	if (kd->enabled) {
		kd->regs[KDRV_REG_STATUS] ^= KDRV_STATUS_HEARTBEAT;
		kd->regs[KDRV_REG_COUNTER]++;
	}
	kd->polls++;

	if (kd->inject_error) {
		kd->inject_error = 0;
		kd->errors++;
		reported = true;
	}

	next_ms = kd->poll_ms;
	mutex_unlock(&kd->lock);

	if (reported)
		dev_warn_ratelimited(kd->dev,
				     "injected error consumed (errors=%llu)\n",
				     (unsigned long long)kd->errors);

	/* Re-arm only while started; kdrv_wq_stop() sets running = 0 first. */
	if (!atomic_read(&kd->running))
		return;

	schedule_delayed_work(&kd->poll_work, msecs_to_jiffies(next_ms));
}

void kdrv_wq_start(struct kdrv_dev *kd)
{
	u32 ms;

	if (atomic_read(&kd->running))
		return;

	mutex_lock(&kd->lock);
	ms = kd->poll_ms;
	mutex_unlock(&kd->lock);

	atomic_set(&kd->running, 1);
	schedule_delayed_work(&kd->poll_work, msecs_to_jiffies(ms));
}

void kdrv_wq_stop(struct kdrv_dev *kd)
{
	if (!atomic_read(&kd->running))
		return;

	atomic_set(&kd->running, 0);
	cancel_delayed_work_sync(&kd->poll_work);
}

void kdrv_wq_reschedule(struct kdrv_dev *kd)
{
	u32 ms;

	if (!atomic_read(&kd->running))
		return;

	mutex_lock(&kd->lock);
	ms = kd->poll_ms;
	mutex_unlock(&kd->lock);

	mod_delayed_work(system_wq, &kd->poll_work, msecs_to_jiffies(ms));
}

void kdrv_wq_trigger(struct kdrv_dev *kd)
{
	if (!atomic_read(&kd->running))
		return;

	mod_delayed_work(system_wq, &kd->poll_work, 0);
}
