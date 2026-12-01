// SPDX-License-Identifier: GPL-2.0
/*
 * SoC information for CVITEK / Sophgo CV180x, CV181x and SG200x: registers a
 * soc device, so that userspace finds the chip's factory serial number at
 * /sys/devices/soc0/serial_number.
 *
 * The serial number is the four FTSN words of the eFuse, read through the
 * eFuse driver, which switches the eFuse clock on around each read. (A read
 * of those registers with the clock off stops the system.)
 */

#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/sys_soc.h>
#include <linux/cv180x_efuse.h>

/* Offsets in the eFuse shadow area. */
#define CVI_EFUSE_FTSN1		0x04
#define CVI_EFUSE_FTSN_WORDS	4

static int __init cvi_socinfo_init(void)
{
	struct soc_device_attribute *attr;
	struct soc_device *soc;
	struct device_node *root;
	u32 sn[CVI_EFUSE_FTSN_WORDS];
	const char *compatible = NULL;
	int i;

	for (i = 0; i < CVI_EFUSE_FTSN_WORDS; i++) {
		s64 v = cvi_efuse_read_from_shadow(CVI_EFUSE_FTSN1 + 4 * i);

		if (v < 0) {
			pr_err("cvi-socinfo: cannot read the eFuse: %lld\n", v);
			return v;
		}
		sn[i] = v;
	}

	attr = kzalloc(sizeof(*attr), GFP_KERNEL);
	if (!attr)
		return -ENOMEM;

	root = of_find_node_by_path("/");
	if (root) {
		of_property_read_string(root, "model", &attr->machine);
		of_property_read_string(root, "compatible", &compatible);
		of_node_put(root);
	}
	attr->family = "CVITEK";
	/* "cvitek,cv180x" -> "cv180x" */
	if (compatible)
		attr->soc_id = strchr(compatible, ',') ? strchr(compatible, ',') + 1 : compatible;
	attr->serial_number = kasprintf(GFP_KERNEL, "%08x%08x%08x%08x",
					sn[0], sn[1], sn[2], sn[3]);

	soc = soc_device_register(attr);
	if (IS_ERR(soc)) {
		kfree(attr->serial_number);
		kfree(attr);
		return PTR_ERR(soc);
	}

	pr_info("cvi-socinfo: %s, serial number %s\n",
		attr->soc_id ? attr->soc_id : "?", attr->serial_number);
	return 0;
}
/* After the eFuse driver, which is an ordinary device initcall. */
late_initcall(cvi_socinfo_init);
