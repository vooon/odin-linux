// SPDX-License-Identifier: GPL-2.0-only
/*
 * Sophgo SoC eFuse driver
 *
 * Copyright (C) 2023 Jisheng Zhang <jszhang@kernel.org>
 */

#include <linux/clk.h>
#include <linux/io.h>
#include <linux/mod_devicetable.h>
#include <linux/module.h>
#include <linux/nvmem-provider.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/string.h>
#include <linux/sys_soc.h>

#define CV1800B_EFUSE_CONTENT_BASE	0x100
#define CV1800B_EFUSE_CONTENT_SIZE	0x100

/* Serial number of the chip, Sophgo's names are FTSN1 to FTSN4 */
#define CV1800B_EFUSE_SN		0x04
#define CV1800B_EFUSE_SN_WORDS		4

struct sophgo_efuses_priv {
	void __iomem *base;
	struct clk_bulk_data clks[2];
};

static int sophgo_efuses_read(void *context, unsigned int offset, void *val,
			      size_t bytes)
{
	struct sophgo_efuses_priv *priv = context;
	u32 *dst = val;
	int ret;

	/* With a clock off, an access to the registers hangs the bus. */
	ret = clk_bulk_prepare_enable(ARRAY_SIZE(priv->clks), priv->clks);
	if (ret)
		return ret;

	while (bytes >= sizeof(u32)) {
		*dst++ = readl_relaxed(priv->base + CV1800B_EFUSE_CONTENT_BASE + offset);
		bytes -= sizeof(u32);
		offset += sizeof(u32);
	}

	clk_bulk_disable_unprepare(ARRAY_SIZE(priv->clks), priv->clks);

	return 0;
}

static void sophgo_efuses_soc_unregister(void *soc)
{
	soc_device_unregister(soc);
}

static int sophgo_efuses_register_soc(struct device *dev,
				      struct sophgo_efuses_priv *priv)
{
	struct soc_device_attribute *attr;
	struct soc_device *soc;
	u32 sn[CV1800B_EFUSE_SN_WORDS];
	const char *name;
	int ret;

	ret = sophgo_efuses_read(priv, CV1800B_EFUSE_SN, sn, sizeof(sn));
	if (ret)
		return ret;

	attr = devm_kzalloc(dev, sizeof(*attr), GFP_KERNEL);
	if (!attr)
		return -ENOMEM;

	attr->family = "Sophgo";

	/* The last compatible of the root node is the SoC: "sophgo,sg2002" */
	ret = of_property_count_strings(of_root, "compatible");
	if (ret > 0 && !of_property_read_string_index(of_root, "compatible",
						      ret - 1, &name) &&
	    strstarts(name, "sophgo,"))
		attr->soc_id = name + strlen("sophgo,");

	/* All zero: not programmed. */
	if (memchr_inv(sn, 0, sizeof(sn))) {
		attr->serial_number = devm_kasprintf(dev, GFP_KERNEL,
						     "%08x%08x%08x%08x",
						     sn[0], sn[1], sn[2], sn[3]);
		if (!attr->serial_number)
			return -ENOMEM;
	}

	soc = soc_device_register(attr);
	if (IS_ERR(soc))
		return PTR_ERR(soc);

	return devm_add_action_or_reset(dev, sophgo_efuses_soc_unregister, soc);
}

static int sophgo_efuses_probe(struct platform_device *pdev)
{
	struct sophgo_efuses_priv *priv;
	struct nvmem_config config = {
		.dev = &pdev->dev,
		.add_legacy_fixed_of_cells = true,
		.read_only = true,
		.reg_read = sophgo_efuses_read,
		.stride = sizeof(u32),
		.word_size = sizeof(u32),
		.name = "sophgo_efuse_nvmem",
		.id = NVMEM_DEVID_AUTO,
		.root_only = true,
	};
	int ret;

	priv = devm_kzalloc(&pdev->dev, sizeof(*priv), GFP_KERNEL);
	if (!priv)
		return -ENOMEM;

	priv->base = devm_platform_ioremap_resource(pdev, 0);
	if (IS_ERR(priv->base))
		return PTR_ERR(priv->base);

	priv->clks[0].id = "efuse";
	priv->clks[1].id = "apb";
	ret = devm_clk_bulk_get(&pdev->dev, ARRAY_SIZE(priv->clks), priv->clks);
	if (ret)
		return dev_err_probe(&pdev->dev, ret, "no clocks\n");

	config.priv = priv;
	config.size = CV1800B_EFUSE_CONTENT_SIZE;

	ret = PTR_ERR_OR_ZERO(devm_nvmem_register(config.dev, &config));
	if (ret)
		return ret;

	ret = sophgo_efuses_register_soc(&pdev->dev, priv);
	if (ret)
		dev_warn(&pdev->dev, "no SoC information: %d\n", ret);

	return 0;
}

static const struct of_device_id sophgo_efuses_of_match[] = {
	{ .compatible = "sophgo,cv1800b-efuse", },
	{}
};

MODULE_DEVICE_TABLE(of, sophgo_efuses_of_match);

static struct platform_driver sophgo_efuses_driver = {
	.driver = {
		.name = "sophgo_efuse",
		.of_match_table = sophgo_efuses_of_match,
	},
	.probe = sophgo_efuses_probe,
};

module_platform_driver(sophgo_efuses_driver);

MODULE_AUTHOR("Jisheng Zhang <jszhang@kernel.org>");
MODULE_DESCRIPTION("Sophgo SoC eFuse driver");
MODULE_LICENSE("GPL");
