// SPDX-License-Identifier: GPL-2.0-or-later
/*
 * Acer Nitro 16 (AN16-51) Linux WMI Platform Profile & Fan & 4-Zone RGB Control Driver
 *
 * Reverse engineered from Acer Nitro 16 (AN16-51) ACPI/WMI DSDT & SSDT tables.
 * Provides:
 *  - Linux platform_profile integration (Quiet, Balanced, Performance, Turbo)
 *  - HWMON sensors for CPU/GPU Fan RPM and Temperatures
 *  - 4-Zone RGB Keyboard Control via Acer Gaming WMI Method 6 (Static Bitmask) & Method 20 (Dynamic Effects)
 *  - Sysfs control interface for gaming modes, turbo toggle & RGB zones
 *  - Hardware Turbo/NitroSense physical key capture via WMI notify & input subsystem
 */

#define pr_fmt(fmt) KBUILD_MODNAME ": " fmt

#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/acpi.h>
#include <linux/wmi.h>
#include <linux/platform_device.h>
#include <linux/platform_profile.h>
#include <linux/hwmon.h>
#include <linux/hwmon-sysfs.h>
#include <linux/input.h>
#include <linux/dmi.h>

#define DRIVER_NAME "acer_nitro16_wmi"
#define DRIVER_VERSION "1.2.0"

/* Acer Nitro / Predator Gaming WMI GUIDs */
#define ACER_GAMING_WMI_GUID        "7A4DDFE7-5B5D-40B4-8595-4408E0CC7F56"
#define ACER_EVENT_WMI_GUID         "676AA15E-6A47-4D9F-A2CC-1E6D18D14026"
#define ACER_GAMING_EVENT_GUID      "A9D77EF6-55E0-4706-B139-96ACE13F2269"

/* Method IDs for Gaming WMI (WMBH) */
#define ACER_WMID_SET_GAMING_LED    0x02
#define ACER_WMID_GET_SENSOR        0x05
#define ACER_WMID_SET_STATIC_LED    0x06
#define ACER_WMID_GET_GAMING_STATE  0x14
#define ACER_WMID_GET_PROFILE       0x15
#define ACER_WMID_SET_PROFILE       0x16
#define ACER_WMID_SET_GAMING_KBBL   20

/* Thermal Profile Codes */
#define ACER_PROFILE_CMD_SET        0x0B
#define ACER_PROFILE_QUIET          0x00
#define ACER_PROFILE_BALANCED       0x01
#define ACER_PROFILE_PERFORMANCE    0x04
#define ACER_PROFILE_TURBO          0x05

/* Sensor Queries for GGSI */
#define SENSOR_CPU_TEMP             0x01
#define SENSOR_CPU_FAN_RPM          0x02
#define SENSOR_GPU_FAN_RPM          0x06
#define SENSOR_GPU_TEMP             0x0A

struct nitro16_data {
	struct platform_device *pdev;
	struct device *pp_dev;
	struct device *hwmon_dev;
	struct input_dev *input;
	enum platform_profile_option current_profile;
	u8 zone_rgb[4][3]; /* R, G, B for 4 zones */
	u8 rgb_mode;       /* 0=Static, 1=Breathing, 2=Neon, 3=Wave, 4=Shifting, 5=Zoom */
	u8 rgb_brightness; /* 0 - 100 */
	u8 rgb_speed;      /* 1 - 9 */
	u8 rgb_direction;  /* 1=R to L, 2=L to R */
	struct mutex lock;
};

static struct nitro16_data *global_nitro_data;

/*
 * Call Acer Gaming WMI Method (WMBH)
 */
static int acer_wmbh_call(u32 method_id, u8 *in_buf, size_t in_len, u8 *out_buf, size_t out_len)
{
	struct acpi_buffer in = { (acpi_size)in_len, in_buf };
	struct acpi_buffer out = { ACPI_ALLOCATE_BUFFER, NULL };
	union acpi_object *obj;
	acpi_status status;
	int ret = 0;

	status = wmi_evaluate_method(ACER_GAMING_WMI_GUID, 0, method_id, &in, &out);
	if (ACPI_FAILURE(status)) {
		pr_err("WMI method 0x%X call failed: %s\n", method_id, acpi_format_exception(status));
		return -EIO;
	}

	obj = (union acpi_object *)out.pointer;
	if (!obj)
		return -ENODATA;

	if (obj->type == ACPI_TYPE_BUFFER && out_buf && out_len > 0) {
		size_t copy_len = min_t(size_t, (size_t)obj->buffer.length, out_len);
		memcpy(out_buf, obj->buffer.pointer, copy_len);
	} else if (obj->type == ACPI_TYPE_INTEGER && out_buf && out_len >= sizeof(u64)) {
		memcpy(out_buf, &obj->integer.value, min_t(size_t, sizeof(u64), out_len));
	}

	kfree(out.pointer);
	return ret;
}

/*
 * Read Fan RPM or Temperature via WMI GGSI interface
 */
static int acer_get_sensor_value(u8 sensor_type, u16 *val)
{
	u8 in_buf[4] = { 0x01, sensor_type, 0x00, 0x00 };
	u8 out_buf[8] = { 0 };
	int ret;

	ret = acer_wmbh_call(ACER_WMID_GET_SENSOR, in_buf, sizeof(in_buf), out_buf, sizeof(out_buf));
	if (ret < 0)
		return ret;

	*val = (u16)out_buf[1] | ((u16)out_buf[2] << 8);
	return 0;
}

/*
 * Set Hardware Thermal / Power Profile
 */
static int acer_set_power_profile(u8 mode)
{
	u8 in_buf[4] = { ACER_PROFILE_CMD_SET, mode, 0x00, 0x00 };
	u8 out_buf[4] = { 0 };
	int ret;

	pr_info("Setting Acer Nitro 16 profile mode to 0x%02X\n", mode);
	ret = acer_wmbh_call(ACER_WMID_SET_PROFILE, in_buf, sizeof(in_buf), out_buf, sizeof(out_buf));
	if (ret < 0) {
		pr_err("Failed to set profile 0x%02X\n", mode);
		return ret;
	}

	return 0;
}

/*
 * Apply RGB lighting configuration via WMBH Method 6 (Static Zone Bitmask) & Method 20 (Dynamic Effects)
 */
static int acer_apply_rgb_lighting(struct nitro16_data *data)
{
	u8 zone_buf[4];
	u8 dynamic_buf[16] = { 0 };
	u8 out_buf[4] = { 0 };
	u64 enable_val = 8ULL | (15ULL << 40);
	struct acpi_buffer in_enable = { sizeof(u64), &enable_val };
	int i;

	/* Enable all 4 zones via Method 2 */
	wmi_evaluate_method(ACER_GAMING_WMI_GUID, 0, ACER_WMID_SET_GAMING_LED, &in_enable, NULL);

	if (data->rgb_mode == 0 || data->rgb_mode == 1) {
		/* Static Mode: Set 4 zones using bitmask (0x01, 0x02, 0x04, 0x08) */
		for (i = 0; i < 4; i++) {
			zone_buf[0] = (u8)(1 << i);
			zone_buf[1] = data->zone_rgb[i][0];
			zone_buf[2] = data->zone_rgb[i][1];
			zone_buf[3] = data->zone_rgb[i][2];

			acer_wmbh_call(ACER_WMID_SET_STATIC_LED, zone_buf, sizeof(zone_buf), out_buf, sizeof(out_buf));
		}

		/* Commit static mode via Method 20 */
		dynamic_buf[0] = 0;
		dynamic_buf[2] = data->rgb_brightness;
		dynamic_buf[9] = 1;
		acer_wmbh_call(ACER_WMID_SET_GAMING_KBBL, dynamic_buf, sizeof(dynamic_buf), out_buf, sizeof(out_buf));
	} else {
		/* Dynamic Effect Modes (1=Breath, 2=Neon, 3=Wave, 4=Shifting, 5=Zoom) */
		u8 hw_mode = data->rgb_mode;
		if (hw_mode > 5) hw_mode = 3;

		dynamic_buf[0] = hw_mode;
		dynamic_buf[1] = data->rgb_speed;
		dynamic_buf[2] = data->rgb_brightness;
		dynamic_buf[3] = (hw_mode == 3) ? 8 : 0;
		dynamic_buf[4] = data->rgb_direction ? data->rgb_direction : 1;
		dynamic_buf[5] = data->zone_rgb[0][0];
		dynamic_buf[6] = data->zone_rgb[0][1];
		dynamic_buf[7] = data->zone_rgb[0][2];
		dynamic_buf[9] = 1;

		acer_wmbh_call(ACER_WMID_SET_GAMING_KBBL, dynamic_buf, sizeof(dynamic_buf), out_buf, sizeof(out_buf));
	}

	return 0;
}

/*
 * Linux platform_profile Operations
 */
static int nitro_profile_probe(void *drvdata, unsigned long *choices)
{
	set_bit(PLATFORM_PROFILE_QUIET, choices);
	set_bit(PLATFORM_PROFILE_BALANCED, choices);
	set_bit(PLATFORM_PROFILE_PERFORMANCE, choices);
	set_bit(PLATFORM_PROFILE_MAX_POWER, choices);
	return 0;
}

static int nitro_profile_get(struct device *dev, enum platform_profile_option *profile)
{
	struct nitro16_data *data = global_nitro_data;

	if (!data)
		return -ENODEV;

	mutex_lock(&data->lock);
	*profile = data->current_profile;
	mutex_unlock(&data->lock);
	return 0;
}

static int nitro_profile_set(struct device *dev, enum platform_profile_option profile)
{
	struct nitro16_data *data = global_nitro_data;
	int ret = 0;
	u8 mode;

	if (!data)
		return -ENODEV;

	switch (profile) {
	case PLATFORM_PROFILE_QUIET:
		mode = ACER_PROFILE_QUIET;
		break;
	case PLATFORM_PROFILE_BALANCED:
		mode = ACER_PROFILE_BALANCED;
		break;
	case PLATFORM_PROFILE_PERFORMANCE:
		mode = ACER_PROFILE_PERFORMANCE;
		break;
	case PLATFORM_PROFILE_MAX_POWER:
		mode = ACER_PROFILE_TURBO;
		break;
	default:
		return -EOPNOTSUPP;
	}

	mutex_lock(&data->lock);
	ret = acer_set_power_profile(mode);
	if (ret == 0)
		data->current_profile = profile;
	mutex_unlock(&data->lock);

	return ret;
}

static const struct platform_profile_ops nitro_profile_ops = {
	.probe = nitro_profile_probe,
	.profile_get = nitro_profile_get,
	.profile_set = nitro_profile_set,
};

/*
 * HWMON Sensor Interface
 */
static umode_t nitro_hwmon_is_visible(const void *drvdata, enum hwmon_sensor_types type,
				      u32 attr, int channel)
{
	switch (type) {
	case hwmon_fan:
		if (attr == hwmon_fan_input || attr == hwmon_fan_label)
			return 0444;
		break;
	case hwmon_temp:
		if (attr == hwmon_temp_input || attr == hwmon_temp_label)
			return 0444;
		break;
	default:
		break;
	}
	return 0;
}

static int nitro_hwmon_read(struct device *dev, enum hwmon_sensor_types type,
			    u32 attr, int channel, long *val)
{
	u16 raw_val = 0;
	int ret;

	switch (type) {
	case hwmon_fan:
		if (attr == hwmon_fan_input) {
			if (channel == 0)
				ret = acer_get_sensor_value(SENSOR_CPU_FAN_RPM, &raw_val);
			else if (channel == 1)
				ret = acer_get_sensor_value(SENSOR_GPU_FAN_RPM, &raw_val);
			else
				return -EOPNOTSUPP;

			if (ret)
				return ret;
			*val = raw_val;
			return 0;
		}
		break;
	case hwmon_temp:
		if (attr == hwmon_temp_input) {
			if (channel == 0)
				ret = acer_get_sensor_value(SENSOR_CPU_TEMP, &raw_val);
			else if (channel == 1)
				ret = acer_get_sensor_value(SENSOR_GPU_TEMP, &raw_val);
			else
				return -EOPNOTSUPP;

			if (ret)
				return ret;
			*val = (long)raw_val * 1000;
			return 0;
		}
		break;
	default:
		break;
	}

	return -EOPNOTSUPP;
}

static int nitro_hwmon_read_string(struct device *dev, enum hwmon_sensor_types type,
				   u32 attr, int channel, const char **str)
{
	switch (type) {
	case hwmon_fan:
		if (attr == hwmon_fan_label) {
			*str = (channel == 0) ? "CPU Fan" : "GPU Fan";
			return 0;
		}
		break;
	case hwmon_temp:
		if (attr == hwmon_temp_label) {
			*str = (channel == 0) ? "CPU Temp" : "GPU Temp";
			return 0;
		}
		break;
	default:
		break;
	}
	return -EOPNOTSUPP;
}

static const struct hwmon_channel_info * const nitro_hwmon_info[] = {
	HWMON_CHANNEL_INFO(fan,
			   HWMON_F_INPUT | HWMON_F_LABEL,
			   HWMON_F_INPUT | HWMON_F_LABEL),
	HWMON_CHANNEL_INFO(temp,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL),
	NULL
};

static const struct hwmon_ops nitro_hwmon_ops = {
	.is_visible = nitro_hwmon_is_visible,
	.read = nitro_hwmon_read,
	.read_string = nitro_hwmon_read_string,
};

static const struct hwmon_chip_info nitro_hwmon_chip_info = {
	.ops = &nitro_hwmon_ops,
	.info = nitro_hwmon_info,
};

/*
 * Sysfs Custom Attributes
 */
static ssize_t turbo_mode_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nitro16_data *data = global_nitro_data;
	bool is_turbo;

	if (!data)
		return -ENODEV;

	mutex_lock(&data->lock);
	is_turbo = (data->current_profile == PLATFORM_PROFILE_MAX_POWER);
	mutex_unlock(&data->lock);

	return sysfs_emit(buf, "%d\n", is_turbo ? 1 : 0);
}

static ssize_t turbo_mode_store(struct device *dev, struct device_attribute *attr,
				const char *buf, size_t count)
{
	struct nitro16_data *data = global_nitro_data;
	bool enable;
	int ret;

	if (!data)
		return -ENODEV;

	ret = kstrtobool(buf, &enable);
	if (ret)
		return ret;

	if (enable)
		ret = nitro_profile_set(&data->pdev->dev, PLATFORM_PROFILE_MAX_POWER);
	else
		ret = nitro_profile_set(&data->pdev->dev, PLATFORM_PROFILE_BALANCED);

	if (ret)
		return ret;

	if (data->pp_dev)
		platform_profile_notify(data->pp_dev);

	return count;
}
static DEVICE_ATTR_RW(turbo_mode);

static ssize_t gaming_mode_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nitro16_data *data = global_nitro_data;
	const char *name = "balanced";

	if (!data)
		return -ENODEV;

	mutex_lock(&data->lock);
	switch (data->current_profile) {
	case PLATFORM_PROFILE_QUIET:
		name = "quiet";
		break;
	case PLATFORM_PROFILE_BALANCED:
		name = "balanced";
		break;
	case PLATFORM_PROFILE_PERFORMANCE:
		name = "performance";
		break;
	case PLATFORM_PROFILE_MAX_POWER:
		name = "turbo";
		break;
	default:
		break;
	}
	mutex_unlock(&data->lock);

	return sysfs_emit(buf, "%s\n", name);
}

static ssize_t gaming_mode_store(struct device *dev, struct device_attribute *attr,
				 const char *buf, size_t count)
{
	struct nitro16_data *data = global_nitro_data;
	enum platform_profile_option profile;
	int ret;

	if (!data)
		return -ENODEV;

	if (sysfs_streq(buf, "quiet"))
		profile = PLATFORM_PROFILE_QUIET;
	else if (sysfs_streq(buf, "balanced"))
		profile = PLATFORM_PROFILE_BALANCED;
	else if (sysfs_streq(buf, "performance"))
		profile = PLATFORM_PROFILE_PERFORMANCE;
	else if (sysfs_streq(buf, "turbo") || sysfs_streq(buf, "max-power"))
		profile = PLATFORM_PROFILE_MAX_POWER;
	else
		return -EINVAL;

	ret = nitro_profile_set(&data->pdev->dev, profile);
	if (ret)
		return ret;

	if (data->pp_dev)
		platform_profile_notify(data->pp_dev);

	return count;
}
static DEVICE_ATTR_RW(gaming_mode);

static int parse_rgb_string(const char *buf, u8 *r, u8 *g, u8 *b)
{
	unsigned int ur, ug, ub, hex_val;
	char clean_buf[32];
	size_t len;

	strncpy(clean_buf, buf, sizeof(clean_buf) - 1);
	clean_buf[sizeof(clean_buf) - 1] = '\0';
	len = strlen(clean_buf);
	while (len > 0 && (clean_buf[len - 1] == '\n' || clean_buf[len - 1] == '\r' || clean_buf[len - 1] == ' '))
		clean_buf[--len] = '\0';

	if (sysfs_streq(clean_buf, "red")) {
		*r = 255; *g = 0; *b = 0; return 0;
	} else if (sysfs_streq(clean_buf, "green")) {
		*r = 0; *g = 255; *b = 0; return 0;
	} else if (sysfs_streq(clean_buf, "blue")) {
		*r = 0; *g = 0; *b = 255; return 0;
	} else if (sysfs_streq(clean_buf, "cyan")) {
		*r = 0; *g = 255; *b = 255; return 0;
	} else if (sysfs_streq(clean_buf, "magenta") || sysfs_streq(clean_buf, "purple")) {
		*r = 255; *g = 0; *b = 255; return 0;
	} else if (sysfs_streq(clean_buf, "yellow")) {
		*r = 255; *g = 255; *b = 0; return 0;
	} else if (sysfs_streq(clean_buf, "white")) {
		*r = 255; *g = 255; *b = 255; return 0;
	} else if (sysfs_streq(clean_buf, "off") || sysfs_streq(clean_buf, "black")) {
		*r = 0; *g = 0; *b = 0; return 0;
	}

	if (sscanf(clean_buf, "%u %u %u", &ur, &ug, &ub) == 3) {
		*r = (u8)min(ur, 255U);
		*g = (u8)min(ug, 255U);
		*b = (u8)min(ub, 255U);
		return 0;
	}

	if (clean_buf[0] == '#') {
		if (sscanf(clean_buf + 1, "%x", &hex_val) == 1) {
			*r = (hex_val >> 16) & 0xFF;
			*g = (hex_val >> 8) & 0xFF;
			*b = hex_val & 0xFF;
			return 0;
		}
	} else if (len == 6 && sscanf(clean_buf, "%x", &hex_val) == 1) {
		*r = (hex_val >> 16) & 0xFF;
		*g = (hex_val >> 8) & 0xFF;
		*b = hex_val & 0xFF;
		return 0;
	}

	return -EINVAL;
}

#define DEFINE_RGB_ZONE_ATTR(zone_num) \
static ssize_t rgb_zone##zone_num##_show(struct device *dev, struct device_attribute *attr, char *buf) \
{ \
	struct nitro16_data *data = global_nitro_data; \
	if (!data) return -ENODEV; \
	return sysfs_emit(buf, "%02X%02X%02X\n", data->zone_rgb[zone_num - 1][0], \
			  data->zone_rgb[zone_num - 1][1], data->zone_rgb[zone_num - 1][2]); \
} \
static ssize_t rgb_zone##zone_num##_store(struct device *dev, struct device_attribute *attr, \
					  const char *buf, size_t count) \
{ \
	struct nitro16_data *data = global_nitro_data; \
	u8 r, g, b; \
	int ret; \
	if (!data) return -ENODEV; \
	ret = parse_rgb_string(buf, &r, &g, &b); \
	if (ret) return ret; \
	mutex_lock(&data->lock); \
	data->zone_rgb[zone_num - 1][0] = r; \
	data->zone_rgb[zone_num - 1][1] = g; \
	data->zone_rgb[zone_num - 1][2] = b; \
	ret = acer_apply_rgb_lighting(data); \
	mutex_unlock(&data->lock); \
	return ret ? ret : count; \
} \
static DEVICE_ATTR_RW(rgb_zone##zone_num)

DEFINE_RGB_ZONE_ATTR(1);
DEFINE_RGB_ZONE_ATTR(2);
DEFINE_RGB_ZONE_ATTR(3);
DEFINE_RGB_ZONE_ATTR(4);

static ssize_t rgb_all_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nitro16_data *data = global_nitro_data;
	if (!data) return -ENODEV;
	return sysfs_emit(buf, "%02X%02X%02X\n", data->zone_rgb[0][0],
			  data->zone_rgb[0][1], data->zone_rgb[0][2]);
}

static ssize_t rgb_all_store(struct device *dev, struct device_attribute *attr,
			     const char *buf, size_t count)
{
	struct nitro16_data *data = global_nitro_data;
	u8 r, g, b;
	int i, ret;
	if (!data) return -ENODEV;
	ret = parse_rgb_string(buf, &r, &g, &b);
	if (ret) return ret;

	mutex_lock(&data->lock);
	for (i = 0; i < 4; i++) {
		data->zone_rgb[i][0] = r;
		data->zone_rgb[i][1] = g;
		data->zone_rgb[i][2] = b;
	}
	ret = acer_apply_rgb_lighting(data);
	mutex_unlock(&data->lock);
	return ret ? ret : count;
}
static DEVICE_ATTR_RW(rgb_all);

static ssize_t rgb_mode_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nitro16_data *data = global_nitro_data;
	const char *name = "static";
	if (!data) return -ENODEV;
	switch (data->rgb_mode) {
	case 0:
	case 1: name = "static"; break;
	case 2: name = "neon"; break;
	case 3: name = "wave"; break;
	case 4: name = "shifting"; break;
	case 5: name = "zoom"; break;
	case 6: name = "breathing"; break;
	default: break;
	}
	return sysfs_emit(buf, "%s\n", name);
}

static ssize_t rgb_mode_store(struct device *dev, struct device_attribute *attr,
			      const char *buf, size_t count)
{
	struct nitro16_data *data = global_nitro_data;
	u8 mode = 0;
	int ret;
	if (!data) return -ENODEV;

	if (sysfs_streq(buf, "static") || sysfs_streq(buf, "0"))
		mode = 0;
	else if (sysfs_streq(buf, "breathing") || sysfs_streq(buf, "breath") || sysfs_streq(buf, "1"))
		mode = 1;
	else if (sysfs_streq(buf, "neon") || sysfs_streq(buf, "2"))
		mode = 2;
	else if (sysfs_streq(buf, "wave") || sysfs_streq(buf, "3") || sysfs_streq(buf, "rainbow"))
		mode = 3;
	else if (sysfs_streq(buf, "shifting") || sysfs_streq(buf, "shift") || sysfs_streq(buf, "4"))
		mode = 4;
	else if (sysfs_streq(buf, "zoom") || sysfs_streq(buf, "5"))
		mode = 5;
	else
		return -EINVAL;

	mutex_lock(&data->lock);
	data->rgb_mode = mode;
	ret = acer_apply_rgb_lighting(data);
	mutex_unlock(&data->lock);
	return ret ? ret : count;
}
static DEVICE_ATTR_RW(rgb_mode);

static ssize_t rgb_brightness_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nitro16_data *data = global_nitro_data;
	if (!data) return -ENODEV;
	return sysfs_emit(buf, "%u\n", data->rgb_brightness);
}

static ssize_t rgb_brightness_store(struct device *dev, struct device_attribute *attr,
				    const char *buf, size_t count)
{
	struct nitro16_data *data = global_nitro_data;
	unsigned int val;
	int ret;
	if (!data) return -ENODEV;
	ret = kstrtouint(buf, 10, &val);
	if (ret) return ret;
	if (val > 100) val = 100;

	mutex_lock(&data->lock);
	data->rgb_brightness = (u8)val;
	ret = acer_apply_rgb_lighting(data);
	mutex_unlock(&data->lock);
	return ret ? ret : count;
}
static DEVICE_ATTR_RW(rgb_brightness);

static ssize_t rgb_speed_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	struct nitro16_data *data = global_nitro_data;
	if (!data) return -ENODEV;
	return sysfs_emit(buf, "%u\n", data->rgb_speed);
}

static ssize_t rgb_speed_store(struct device *dev, struct device_attribute *attr,
			       const char *buf, size_t count)
{
	struct nitro16_data *data = global_nitro_data;
	unsigned int val;
	int ret;
	if (!data) return -ENODEV;
	ret = kstrtouint(buf, 10, &val);
	if (ret) return ret;
	if (val < 1) val = 1;
	if (val > 9) val = 9;

	mutex_lock(&data->lock);
	data->rgb_speed = (u8)val;
	ret = acer_apply_rgb_lighting(data);
	mutex_unlock(&data->lock);
	return ret ? ret : count;
}
static DEVICE_ATTR_RW(rgb_speed);

/*
 * Direct Sensor Readers
 */
static ssize_t cpu_fan_rpm_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	u16 rpm = 0;
	int ret = acer_get_sensor_value(SENSOR_CPU_FAN_RPM, &rpm);
	if (ret)
		return ret;
	return sysfs_emit(buf, "%u\n", rpm);
}
static DEVICE_ATTR_RO(cpu_fan_rpm);

static ssize_t gpu_fan_rpm_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	u16 rpm = 0;
	int ret = acer_get_sensor_value(SENSOR_GPU_FAN_RPM, &rpm);
	if (ret)
		return ret;
	return sysfs_emit(buf, "%u\n", rpm);
}
static DEVICE_ATTR_RO(gpu_fan_rpm);

static ssize_t cpu_temp_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	u16 temp = 0;
	int ret = acer_get_sensor_value(SENSOR_CPU_TEMP, &temp);
	if (ret)
		return ret;
	return sysfs_emit(buf, "%u\n", temp);
}
static DEVICE_ATTR_RO(cpu_temp);

static ssize_t gpu_temp_show(struct device *dev, struct device_attribute *attr, char *buf)
{
	u16 temp = 0;
	int ret = acer_get_sensor_value(SENSOR_GPU_TEMP, &temp);
	if (ret)
		return ret;
	return sysfs_emit(buf, "%u\n", temp);
}
static DEVICE_ATTR_RO(gpu_temp);

static struct attribute *nitro_attrs[] = {
	&dev_attr_turbo_mode.attr,
	&dev_attr_gaming_mode.attr,
	&dev_attr_cpu_fan_rpm.attr,
	&dev_attr_gpu_fan_rpm.attr,
	&dev_attr_cpu_temp.attr,
	&dev_attr_gpu_temp.attr,
	&dev_attr_rgb_zone1.attr,
	&dev_attr_rgb_zone2.attr,
	&dev_attr_rgb_zone3.attr,
	&dev_attr_rgb_zone4.attr,
	&dev_attr_rgb_all.attr,
	&dev_attr_rgb_mode.attr,
	&dev_attr_rgb_brightness.attr,
	&dev_attr_rgb_speed.attr,
	NULL
};

static const struct attribute_group nitro_group = {
	.attrs = nitro_attrs,
};

static const struct attribute_group *nitro_groups[] = {
	&nitro_group,
	NULL
};

/*
 * Cycle through all 4 profiles: Quiet -> Balanced -> Performance -> Turbo -> Quiet
 */
static void nitro_cycle_power_profile(struct nitro16_data *data)
{
	enum platform_profile_option next_profile;

	if (!data)
		return;

	mutex_lock(&data->lock);
	switch (data->current_profile) {
	case PLATFORM_PROFILE_QUIET:
		next_profile = PLATFORM_PROFILE_BALANCED;
		break;
	case PLATFORM_PROFILE_BALANCED:
		next_profile = PLATFORM_PROFILE_PERFORMANCE;
		break;
	case PLATFORM_PROFILE_PERFORMANCE:
		next_profile = PLATFORM_PROFILE_MAX_POWER;
		break;
	case PLATFORM_PROFILE_MAX_POWER:
	default:
		next_profile = PLATFORM_PROFILE_QUIET;
		break;
	}
	mutex_unlock(&data->lock);

	pr_info("Cycling power profile to %d\n", next_profile);
	nitro_profile_set(&data->pdev->dev, next_profile);

	if (data->pp_dev)
		platform_profile_notify(data->pp_dev);
}

/*
 * WMI Notify Handler for Turbo / Nitro hotkeys
 */
static void nitro_wmi_notify(union acpi_object *obj, void *context)
{
	struct nitro16_data *data = global_nitro_data;
	u32 event_code = 0;

	if (obj && obj->type == ACPI_TYPE_INTEGER)
		event_code = (u32)obj->integer.value;
	else if (obj && obj->type == ACPI_TYPE_BUFFER && obj->buffer.length >= 4)
		event_code = *(u32 *)obj->buffer.pointer;

	pr_info("Received WMI event notification: 0x%X\n", event_code);

	if (!data)
		return;

	if (data->input) {
		input_report_key(data->input, KEY_PROG1, 1);
		input_sync(data->input);
		input_report_key(data->input, KEY_PROG1, 0);
		input_sync(data->input);
	}

	nitro_cycle_power_profile(data);
}

static int nitro_init_input(struct nitro16_data *data)
{
	int ret;

	data->input = input_allocate_device();
	if (!data->input)
		return -ENOMEM;

	data->input->name = "Acer Nitro 16 Special Keys";
	data->input->phys = DRIVER_NAME "/input0";
	data->input->id.bustype = BUS_HOST;
	data->input->dev.parent = &data->pdev->dev;

	set_bit(EV_KEY, data->input->evbit);
	set_bit(KEY_PROG1, data->input->keybit);
	set_bit(KEY_F24, data->input->keybit);

	ret = input_register_device(data->input);
	if (ret) {
		input_free_device(data->input);
		data->input = NULL;
		return ret;
	}

	return 0;
}

static int __init acer_nitro16_init(void)
{
	struct nitro16_data *data;
	int ret;

	pr_info("Initializing Acer Nitro 16 (AN16-51) WMI Driver v%s\n", DRIVER_VERSION);

	if (!wmi_has_guid(ACER_GAMING_WMI_GUID)) {
		pr_err("Acer Gaming WMI GUID %s not found on this system!\n", ACER_GAMING_WMI_GUID);
		return -ENODEV;
	}

	data = kzalloc(sizeof(*data), GFP_KERNEL);
	if (!data)
		return -ENOMEM;

	mutex_init(&data->lock);
	data->current_profile = PLATFORM_PROFILE_BALANCED;
	data->rgb_mode = 0;       /* Static */
	data->rgb_brightness = 100;
	data->rgb_speed = 3;
	data->rgb_direction = 1;
	data->zone_rgb[0][0] = 255; data->zone_rgb[0][1] = 0;   data->zone_rgb[0][2] = 85;  /* Cyber Pink */
	data->zone_rgb[1][0] = 0;   data->zone_rgb[1][1] = 255; data->zone_rgb[1][2] = 255; /* Cyan */
	data->zone_rgb[2][0] = 136; data->zone_rgb[2][1] = 0;   data->zone_rgb[2][2] = 255; /* Purple */
	data->zone_rgb[3][0] = 255; data->zone_rgb[3][1] = 230; data->zone_rgb[3][2] = 0;   /* Yellow */
	global_nitro_data = data;

	/* Create Platform Device */
	data->pdev = platform_device_register_simple(DRIVER_NAME, -1, NULL, 0);
	if (IS_ERR(data->pdev)) {
		ret = PTR_ERR(data->pdev);
		kfree(data);
		return ret;
	}

	/* Create Sysfs Attributes */
	ret = sysfs_create_groups(&data->pdev->dev.kobj, nitro_groups);
	if (ret)
		pr_warn("Failed to create sysfs groups: %d\n", ret);

	/* Register Linux platform_profile */
	data->pp_dev = platform_profile_register(&data->pdev->dev, "acer_nitro16",
						 data, &nitro_profile_ops);
	if (IS_ERR(data->pp_dev)) {
		pr_warn("Failed to register platform profile handler: %ld\n", PTR_ERR(data->pp_dev));
		data->pp_dev = NULL;
	} else {
		pr_info("Registered platform_profile interface successfully.\n");
	}

	/* Register HWMON Sensors */
	data->hwmon_dev = hwmon_device_register_with_info(&data->pdev->dev,
							  "acer_nitro16",
							  data,
							  &nitro_hwmon_chip_info,
							  NULL);
	if (IS_ERR(data->hwmon_dev)) {
		pr_warn("Failed to register hwmon device: %ld\n", PTR_ERR(data->hwmon_dev));
		data->hwmon_dev = NULL;
	} else {
		pr_info("Registered HWMON device (Fan RPM & Temp) successfully.\n");
	}

	/* Register Input Device for Hotkeys */
	ret = nitro_init_input(data);
	if (ret)
		pr_warn("Failed to register input device: %d\n", ret);

	/* Install WMI Event Handlers */
	wmi_install_notify_handler(ACER_EVENT_WMI_GUID, nitro_wmi_notify, data);
	wmi_install_notify_handler(ACER_GAMING_EVENT_GUID, nitro_wmi_notify, data);

	/* Set initial profile to Balanced and apply default RGB */
	acer_set_power_profile(ACER_PROFILE_BALANCED);
	acer_apply_rgb_lighting(data);

	pr_info("Acer Nitro 16 WMI driver v%s loaded successfully!\n", DRIVER_VERSION);
	return 0;
}

static void __exit acer_nitro16_exit(void)
{
	struct nitro16_data *data = global_nitro_data;

	pr_info("Unloading Acer Nitro 16 WMI Driver...\n");

	if (!data)
		return;

	wmi_remove_notify_handler(ACER_EVENT_WMI_GUID);
	wmi_remove_notify_handler(ACER_GAMING_EVENT_GUID);

	if (data->input)
		input_unregister_device(data->input);

	if (data->hwmon_dev)
		hwmon_device_unregister(data->hwmon_dev);

	if (data->pp_dev)
		platform_profile_remove(data->pp_dev);

	sysfs_remove_groups(&data->pdev->dev.kobj, nitro_groups);
	platform_device_unregister(data->pdev);

	kfree(data);
	global_nitro_data = NULL;
	pr_info("Acer Nitro 16 WMI driver unloaded.\n");
}

module_init(acer_nitro16_init);
module_exit(acer_nitro16_exit);

MODULE_AUTHOR("Antigravity Reverse Engineering Team");
MODULE_DESCRIPTION("Acer Nitro 16 (AN16-51) Gaming Profile, Fan & RGB Control WMI Driver");
MODULE_LICENSE("GPL");
MODULE_VERSION(DRIVER_VERSION);
