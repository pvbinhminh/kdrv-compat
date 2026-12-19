/* SPDX-License-Identifier: GPL-2.0 */
/*
 * platdrv_main.c - probe/remove half of the reference driver.
 *
 * The device is registered by the module itself (no DT, no ACPI, no real
 * hardware), so the whole load/unload path can be exercised in a VM or even on
 * a developer laptop.
 */

#include <linux/err.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/string.h>

#include "kcompat.h"
#include "kdrv.h"

static struct class *kdrv_class;
static struct platform_device *kdrv_pdev;

static int kdrv_probe(struct platform_device *pdev)
{
	struct kdrv_dev *kd;
	struct resource *res;
	const u32 *init_regs;
	int ret;

	kd = devm_kzalloc(&pdev->dev, sizeof(*kd), GFP_KERNEL);
	if (!kd)
		return -ENOMEM;

	kd->dev = &pdev->dev;
	kd->pdev = pdev;
	kd->cls = kdrv_class;
	kd->poll_ms = KDRV_POLL_DEF_MS;
	kd->enabled = true;
	mutex_init(&kd->lock);
	atomic_set(&kd->running, 0);
	INIT_DELAYED_WORK(&kd->poll_work, kdrv_poll_work);

	/*
	 * A real driver would devm_ioremap_resource() here.  This one only
	 * checks that the resource exists and then talks to a heap-backed
	 * register window, which keeps the module safe to load anywhere.
	 */
	res = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	if (!res) {
		dev_err(&pdev->dev, "missing IORESOURCE_MEM resource\n");
		return -ENODEV;
	}

	kd->regs = devm_kcalloc(&pdev->dev, KDRV_NUM_REGS, sizeof(*kd->regs),
				GFP_KERNEL);
	if (!kd->regs)
		return -ENOMEM;

	init_regs = dev_get_platdata(&pdev->dev);
	if (init_regs)
		memcpy(kd->regs, init_regs, KDRV_NUM_REGS * sizeof(*kd->regs));

	platform_set_drvdata(pdev, kd);

	ret = kdrv_sysfs_register(kd);
	if (ret) {
		dev_err(&pdev->dev, "sysfs registration failed: %d\n", ret);
		platform_set_drvdata(pdev, NULL);
		return ret;
	}

	kdrv_debugfs_init(kd);
	kdrv_wq_start(kd);

	dev_info(&pdev->dev,
		 "probed: %d regs at %pa, poll %u ms, kernel api level %d\n",
		 KDRV_NUM_REGS, &res->start, kd->poll_ms, KDRV_API_LEVEL);

	return 0;
}

KDRV_PDEV_REMOVE_SIG(kdrv_remove)
{
	struct kdrv_dev *kd = platform_get_drvdata(pdev);

	if (!kd) {
		dev_warn(&pdev->dev, "remove() without drvdata\n");
		KDRV_REMOVE_RETURN;
	}

	kdrv_wq_stop(kd);
	kdrv_debugfs_exit(kd);
	kdrv_sysfs_unregister(kd);
	platform_set_drvdata(pdev, NULL);

	dev_info(&pdev->dev, "removed (polls=%llu, errors=%llu)\n",
		 (unsigned long long)kd->polls, (unsigned long long)kd->errors);

	KDRV_REMOVE_RETURN;
}

static const struct of_device_id kdrv_of_match[] = {
	{ .compatible = "kdrv,platdrv" },
	{ }
};
MODULE_DEVICE_TABLE(of, kdrv_of_match);

static struct platform_driver kdrv_driver = {
	.probe = kdrv_probe,
	KDRV_PDEV_REMOVE_ENTRY(kdrv_remove),
	.driver = {
		.name = KDRV_NAME,
		.of_match_table = kdrv_of_match,
	},
};

/* Initial contents of the emulated register window. */
static const u32 kdrv_initial_regs[KDRV_NUM_REGS] = {
	0x00000000,	/* status  */
	0x00000001,	/* ctrl    */
	0x00000000,	/* counter */
	0x00000000, 0x00000000, 0x00000000, 0x00000000,
	0x5a5a5a5a,	/* signature */
};

static struct resource kdrv_res = {
	.start = 0,
	.end = 0x1000 - 1,
	.flags = IORESOURCE_MEM,
};

static struct platform_device_info kdrv_pdevinfo = {
	.name = KDRV_NAME,
	.id = 0,
	.res = &kdrv_res,
	.num_res = 1,
	.data = kdrv_initial_regs,
	.size_data = sizeof(kdrv_initial_regs),
};

static int __init kdrv_init(void)
{
	int ret;

	kdrv_class = kdrv_class_create(KDRV_NAME);
	if (IS_ERR(kdrv_class)) {
		ret = PTR_ERR(kdrv_class);
		kdrv_class = NULL;
		pr_err(KDRV_NAME ": class_create failed: %d\n", ret);
		return ret;
	}

	kdrv_pdev = platform_device_register_full(&kdrv_pdevinfo);
	if (IS_ERR(kdrv_pdev)) {
		ret = PTR_ERR(kdrv_pdev);
		kdrv_pdev = NULL;
		pr_err(KDRV_NAME ": platform_device_register_full failed: %d\n",
		       ret);
		goto err_class;
	}

	ret = platform_driver_register(&kdrv_driver);
	if (ret) {
		pr_err(KDRV_NAME ": platform_driver_register failed: %d\n", ret);
		goto err_pdev;
	}

	pr_info(KDRV_NAME ": loaded %s (kernel api level %d / %s)\n",
		KDRV_MODULE_VERSION, KDRV_API_LEVEL, kdrv_api_level_name());
	return 0;

err_pdev:
	platform_device_unregister(kdrv_pdev);
	kdrv_pdev = NULL;
err_class:
	kdrv_class_destroy(kdrv_class);
	kdrv_class = NULL;
	return ret;
}

static void __exit kdrv_exit(void)
{
	platform_driver_unregister(&kdrv_driver);
	if (kdrv_pdev) {
		platform_device_unregister(kdrv_pdev);
		kdrv_pdev = NULL;
	}
	kdrv_class_destroy(kdrv_class);
	kdrv_class = NULL;
	pr_info(KDRV_NAME ": unloaded\n");
}

module_init(kdrv_init);
module_exit(kdrv_exit);

MODULE_AUTHOR("kdrv-compat");
MODULE_DESCRIPTION("Reference platform driver kept alive across Linux 5.10 -> 6.12+");
MODULE_LICENSE("GPL");
MODULE_VERSION(KDRV_MODULE_VERSION);
