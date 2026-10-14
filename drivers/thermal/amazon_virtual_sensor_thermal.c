/*
 * Amazon virtual sensor thermal driver
 *
 * Copyright (C) 2020 Amazon.com, Inc. or its affiliates. All Rights Reserved.
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 */

#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/slab.h>
#include <linux/thermal.h>

#define DMF 1000
#define ZONE_PARAMS 6

struct virtual_sensor_zone {
	const char *name;
	struct thermal_zone_device *tz;
	int offset;
	int alpha;
	int weight;
	int min;
	int max;
	long off_temp;
};

struct virtual_sensor {
	struct device *dev;
	struct thermal_zone_device *tzd;
	struct mutex lock;
	int num_zones;
	struct virtual_sensor_zone zones[];
};

static int virtual_sensor_get_temp(void *data, int *t)
{
	struct virtual_sensor *vs = data;
	long tempv = 0;
	int i;

	mutex_lock(&vs->lock);

	for (i = 0; i < vs->num_zones; i++) {
		struct virtual_sensor_zone *zone = &vs->zones[i];
		int temp;

		if (!zone->weight)
			continue;

		if (!zone->tz) {
			zone->tz = thermal_zone_get_zone_by_name(zone->name);
			if (IS_ERR(zone->tz)) {
				zone->tz = NULL;
				continue;
			}
		}

		if (thermal_zone_get_temp(zone->tz, &temp))
			continue;

		if (zone->min || zone->max)
			temp = clamp(temp, zone->min, zone->max);

		if (!zone->off_temp) {
			zone->off_temp = temp - zone->offset;
		} else {
			zone->off_temp = zone->alpha * (temp - zone->offset) +
				(DMF - zone->alpha) * zone->off_temp;
			zone->off_temp /= DMF;
		}

		tempv += (zone->weight * zone->off_temp) / DMF;
	}

	mutex_unlock(&vs->lock);

	*t = tempv;
	return 0;
}

static const struct thermal_zone_of_device_ops virtual_sensor_ops = {
	.get_temp = virtual_sensor_get_temp,
};

static ssize_t params_show(struct device *dev, struct device_attribute *attr,
			   char *buf)
{
	struct virtual_sensor *vs = dev_get_drvdata(dev);
	ssize_t n = 0;
	int i;

	mutex_lock(&vs->lock);
	for (i = 0; i < vs->num_zones; i++) {
		struct virtual_sensor_zone *zone = &vs->zones[i];

		n += scnprintf(buf + n, PAGE_SIZE - n,
			       "%s offset %d alpha %d weight %d min %d max %d\n",
			       zone->name, zone->offset, zone->alpha,
			       zone->weight, zone->min, zone->max);
	}
	mutex_unlock(&vs->lock);

	return n;
}

static ssize_t params_store(struct device *dev, struct device_attribute *attr,
			    const char *buf, size_t count)
{
	struct virtual_sensor *vs = dev_get_drvdata(dev);
	char name[THERMAL_NAME_LENGTH], param[16];
	int value, i;

	if (sscanf(buf, "%19s %15s %d", name, param, &value) != 3)
		return -EINVAL;

	mutex_lock(&vs->lock);
	for (i = 0; i < vs->num_zones; i++) {
		struct virtual_sensor_zone *zone = &vs->zones[i];

		if (strcmp(zone->name, name))
			continue;

		if (!strcmp(param, "offset"))
			zone->offset = value;
		else if (!strcmp(param, "alpha"))
			zone->alpha = value;
		else if (!strcmp(param, "weight"))
			zone->weight = value;
		else if (!strcmp(param, "min"))
			zone->min = value;
		else if (!strcmp(param, "max"))
			zone->max = value;
		zone->off_temp = 0;
	}
	mutex_unlock(&vs->lock);

	return count;
}

static DEVICE_ATTR_RW(params);

static int virtual_sensor_probe(struct platform_device *pdev)
{
	struct device_node *np = pdev->dev.of_node;
	struct device_node *list;
	struct virtual_sensor *vs;
	int count, i, ret;

	list = of_get_child_by_name(np, "zone-list");
	if (!list) {
		dev_err(&pdev->dev, "missing zone-list\n");
		return -EINVAL;
	}

	count = of_property_count_strings(list, "zone-names");
	if (count <= 0) {
		dev_err(&pdev->dev, "missing zone-names\n");
		ret = -EINVAL;
		goto out_put;
	}

	vs = devm_kzalloc(&pdev->dev, sizeof(*vs) +
			  count * sizeof(struct virtual_sensor_zone), GFP_KERNEL);
	if (!vs) {
		ret = -ENOMEM;
		goto out_put;
	}

	vs->dev = &pdev->dev;
	vs->num_zones = count;
	mutex_init(&vs->lock);

	for (i = 0; i < count; i++) {
		struct virtual_sensor_zone *zone = &vs->zones[i];
		u32 params[ZONE_PARAMS];

		ret = of_property_read_string_index(list, "zone-names", i,
						    &zone->name);
		if (ret)
			goto out_put;

		ret = of_property_read_u32_array(list, zone->name, params,
						 ZONE_PARAMS);
		if (ret) {
			dev_err(&pdev->dev, "invalid params for %s\n",
				zone->name);
			goto out_put;
		}

		zone->offset = params[0] ? (int)params[1] : -(int)params[1];
		zone->alpha = params[2];
		zone->weight = params[3];
		zone->min = (int)params[4];
		zone->max = (int)params[5];
	}

	platform_set_drvdata(pdev, vs);

	vs->tzd = thermal_zone_of_sensor_register(&pdev->dev, 0, vs,
						  &virtual_sensor_ops);
	if (IS_ERR(vs->tzd)) {
		ret = PTR_ERR(vs->tzd);
		dev_err(&pdev->dev, "failed to register sensor: %d\n", ret);
		goto out_put;
	}

	ret = device_create_file(&pdev->dev, &dev_attr_params);
	if (ret)
		dev_warn(&pdev->dev, "failed to create params attr\n");

	ret = 0;

out_put:
	of_node_put(list);
	return ret;
}

static int virtual_sensor_remove(struct platform_device *pdev)
{
	struct virtual_sensor *vs = platform_get_drvdata(pdev);

	device_remove_file(&pdev->dev, &dev_attr_params);
	thermal_zone_of_sensor_unregister(&pdev->dev, vs->tzd);

	return 0;
}

static const struct of_device_id virtual_sensor_of_match[] = {
	{ .compatible = "amazon,virtual_sensor", },
	{ },
};
MODULE_DEVICE_TABLE(of, virtual_sensor_of_match);

static struct platform_driver virtual_sensor_driver = {
	.probe = virtual_sensor_probe,
	.remove = virtual_sensor_remove,
	.driver = {
		.name = "amazon_virtual_sensor",
		.of_match_table = virtual_sensor_of_match,
	},
};
module_platform_driver(virtual_sensor_driver);

MODULE_DESCRIPTION("Amazon virtual sensor thermal driver");
MODULE_LICENSE("GPL");
