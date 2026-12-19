/* SPDX-License-Identifier: GPL-2.0 */

#include <linux/kernel.h>
#include <linux/version.h>

#include "kcompat.h"

/**
 * kdrv_api_level_name - name of the remove() ABI shape selected at build time.
 *
 * Exposed through debugfs/sysfs so a boot test can assert which branch of
 * kcompat.h a given kernel actually took, instead of trusting that it compiled.
 */
const char *kdrv_api_level_name(void)
{
	return KDRV_API_LEVEL_NAME;
}
