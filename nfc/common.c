/******************************************************************************
 * Copyright (C) 2015, The Linux Foundation. All rights reserved.
 * Copyright (C) 2019-2021 NXP
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA  02111-1307  USA
 *
 ******************************************************************************/
#include <linux/delay.h>

#include "common.h"

int nfc_parse_dt(struct device *dev, struct platform_configs *nfc_configs,
		 uint8_t interface)
{
	struct platform_gpio *nfc_gpio = &nfc_configs->gpio;

	if (!dev->of_node) {
		pr_err("%s: nfc of_node NULL\n", __func__);
		return -EINVAL;
	}

	nfc_gpio->irq = devm_gpiod_get(dev, DTS_IRQ_GPIO_STR, GPIOD_IN);
	if (IS_ERR(nfc_gpio->irq)) {
		pr_err("%s: failed to get irq gpio\n", __func__);
		return PTR_ERR(nfc_gpio->irq);
	}
	pr_info("%s: irq gpio acquired\n", __func__);

	nfc_gpio->ven = devm_gpiod_get(dev, DTS_VEN_GPIO_STR, GPIOD_OUT_LOW);
	if (IS_ERR(nfc_gpio->ven)) {
		pr_err("%s: failed to get ven gpio\n", __func__);
		return PTR_ERR(nfc_gpio->ven);
	}

	/*
	 * dwl_req is optional — some variants (e.g. SN220) do not require a
	 * firmware-download pin. devm_gpiod_get_optional() returns NULL rather
	 * than an error when the property is absent from the device tree.
	 */
	nfc_gpio->dwl_req = devm_gpiod_get_optional(dev, DTS_FWDN_GPIO_STR,
						     GPIOD_OUT_LOW);
	if (IS_ERR(nfc_gpio->dwl_req)) {
		pr_warn("%s: failed to get fw-dwnld gpio, continuing without it\n",
			__func__);
		nfc_gpio->dwl_req = NULL;
	}

	pr_info("%s: irq=%p ven=%p dwl_req=%p\n", __func__,
		nfc_gpio->irq, nfc_gpio->ven, nfc_gpio->dwl_req);
	return 0;
}

void set_valid_gpio(struct gpio_desc *desc, int value)
{
	if (!IS_ERR_OR_NULL(desc)) {
		pr_debug("%s: value %d\n", __func__, value);
		gpiod_set_value(desc, value);
		/* hardware dependent delay */
		usleep_range(NFC_GPIO_SET_WAIT_TIME_US,
			     NFC_GPIO_SET_WAIT_TIME_US + 100);
	}
}

int get_valid_gpio(struct gpio_desc *desc)
{
	if (!IS_ERR_OR_NULL(desc))
		return gpiod_get_value(desc);
	return -EINVAL;
}

void gpio_set_ven(struct nfc_dev *nfc_dev, int value)
{
	struct gpio_desc *ven = nfc_dev->configs.gpio.ven;

	if (gpiod_get_value(ven) != value) {
		pr_debug("%s: value %d\n", __func__, value);
		gpiod_set_value(ven, value);
		/* hardware dependent delay */
		usleep_range(NFC_GPIO_SET_WAIT_TIME_US,
			     NFC_GPIO_SET_WAIT_TIME_US + 100);
	}
}

/**
 * configure_gpio() - finalise GPIO setup after nfc_parse_dt()
 * @desc:	GPIO descriptor obtained by nfc_parse_dt()
 * @flag:	GPIO_OUTPUT, GPIO_IRQ, etc. (see enum gpio_values)
 *
 * Direction is already configured by devm_gpiod_get() inside nfc_parse_dt().
 * For output pins this function is effectively a no-op that validates the
 * descriptor. For the IRQ pin (GPIO_IRQ) it returns the Linux IRQ number via
 * gpiod_to_irq(), mirroring the behaviour of the original gpio_to_irq() call.
 *
 * Returns 0 for output pins on success, the IRQ number (> 0) for GPIO_IRQ,
 * or a negative error code on failure.
 */
int configure_gpio(struct gpio_desc *desc, int flag)
{
	int ret = 0;

	if (IS_ERR_OR_NULL(desc)) {
		/* Optional output pins (e.g. dwl_req) may legitimately be NULL */
		if (flag & GPIO_IRQ) {
			pr_err("%s: invalid gpio descriptor for IRQ\n", __func__);
			return -EINVAL;
		}
		return 0;
	}

	if (flag & GPIO_IRQ) {
		ret = gpiod_to_irq(desc);
		if (ret < 0)
			pr_err("%s: gpiod_to_irq failed: %d\n", __func__, ret);
		else
			pr_debug("%s: gpiod_to_irq successful [%d]\n",
				 __func__, ret);
		return ret;
	}

	pr_debug("%s: gpio configured as output\n", __func__);
	return 0;
}

/**
 * gpio_free_all() - release GPIO resources
 *
 * GPIO descriptors obtained via devm_gpiod_get() / devm_gpiod_get_optional()
 * are released automatically by devres when the device is unbound. There is
 * nothing to do here; the function is retained so that the probe error-path
 * call sites in the SPI and I2C drivers do not need changing.
 */
void gpio_free_all(struct nfc_dev *nfc_dev)
{
}

void nfc_misc_unregister(struct nfc_dev *nfc_dev, int count)
{
	pr_debug("%s: entry\n", __func__);
	device_destroy(nfc_dev->nfc_class, nfc_dev->devno);
	cdev_del(&nfc_dev->c_dev);
	class_destroy(nfc_dev->nfc_class);
	unregister_chrdev_region(nfc_dev->devno, count);
}

int nfc_misc_register(struct nfc_dev *nfc_dev,
		      const struct file_operations *nfc_fops, int count,
		      char *devname, char *classname)
{
	int ret = 0;

	ret = alloc_chrdev_region(&nfc_dev->devno, 0, count, devname);
	if (ret < 0) {
		pr_err("%s: failed to alloc chrdev region ret %d\n", __func__,
		       ret);
		return ret;
	}
	/* class_create() dropped the THIS_MODULE argument in kernel 6.4 */
	nfc_dev->nfc_class = class_create(classname);
	if (IS_ERR(nfc_dev->nfc_class)) {
		ret = PTR_ERR(nfc_dev->nfc_class);
		pr_err("%s: failed to register device class ret %d\n", __func__,
		       ret);
		unregister_chrdev_region(nfc_dev->devno, count);
		return ret;
	}
	cdev_init(&nfc_dev->c_dev, nfc_fops);
	ret = cdev_add(&nfc_dev->c_dev, nfc_dev->devno, count);
	if (ret < 0) {
		pr_err("%s: failed to add cdev ret %d\n", __func__, ret);
		class_destroy(nfc_dev->nfc_class);
		unregister_chrdev_region(nfc_dev->devno, count);
		return ret;
	}
	nfc_dev->nfc_device = device_create(nfc_dev->nfc_class, NULL,
					    nfc_dev->devno, nfc_dev, devname);
	if (IS_ERR(nfc_dev->nfc_device)) {
		ret = PTR_ERR(nfc_dev->nfc_device);
		pr_err("%s: failed to create the device ret %d\n", __func__,
		       ret);
		cdev_del(&nfc_dev->c_dev);
		class_destroy(nfc_dev->nfc_class);
		unregister_chrdev_region(nfc_dev->devno, count);
		return ret;
	}
	return 0;
}

/**
 * nfc_ioctl_power_states() - power control
 * @nfc_dev:    nfc device data structure
 * @arg:    mode that we want to move to
 *
 * Device power control. Depending on the arg value, device moves to
 * different states, refer common.h for args
 *
 * Return: -ENOIOCTLCMD if arg is not supported, 0 in any other case
 */
static int nfc_ioctl_power_states(struct nfc_dev *nfc_dev, unsigned long arg)
{
	int ret = 0;
	struct platform_gpio *nfc_gpio = &nfc_dev->configs.gpio;

	if (arg == NFC_POWER_OFF) {
		/*
		 * We are attempting a hardware reset so let us disable
		 * interrupts to avoid spurious notifications to upper
		 * layers.
		 */
		nfc_dev->nfc_disable_intr(nfc_dev);
		set_valid_gpio(nfc_gpio->dwl_req, 0);
		gpio_set_ven(nfc_dev, 0);
		nfc_dev->nfc_ven_enabled = false;
	} else if (arg == NFC_POWER_ON) {
		nfc_dev->nfc_enable_intr(nfc_dev);
		set_valid_gpio(nfc_gpio->dwl_req, 0);

		gpio_set_ven(nfc_dev, 1);
		nfc_dev->nfc_ven_enabled = true;
	} else if (arg == NFC_FW_DWL_VEN_TOGGLE) {
		/*
		 * We are switching to download Mode, toggle the enable pin
		 * in order to set the NFCC in the new mode
		 */
		nfc_dev->nfc_disable_intr(nfc_dev);
		set_valid_gpio(nfc_gpio->dwl_req, 1);
		nfc_dev->nfc_state = NFC_STATE_FW_DWL;
		gpio_set_ven(nfc_dev, 0);
		gpio_set_ven(nfc_dev, 1);
		nfc_dev->nfc_enable_intr(nfc_dev);
	} else if (arg == NFC_FW_DWL_HIGH) {
		/*
		 * Setting firmware download gpio to HIGH
		 * before FW download start
		 */
		set_valid_gpio(nfc_gpio->dwl_req, 1);
		nfc_dev->nfc_state = NFC_STATE_FW_DWL;

	} else if (arg == NFC_VEN_FORCED_HARD_RESET) {
		nfc_dev->nfc_disable_intr(nfc_dev);
		gpio_set_ven(nfc_dev, 0);
		gpio_set_ven(nfc_dev, 1);
		nfc_dev->nfc_enable_intr(nfc_dev);
	} else if (arg == NFC_FW_DWL_LOW) {
		/*
		 * Setting firmware download gpio to LOW
		 * FW download finished
		 */
		set_valid_gpio(nfc_gpio->dwl_req, 0);
		nfc_dev->nfc_state = NFC_STATE_NCI;
	} else {
		pr_err("%s: bad arg %lu\n", __func__, arg);
		ret = -ENOIOCTLCMD;
	}
	return ret;
}

/**
 * nfc_dev_ioctl - used to set or get data from upper layer.
 * @pfile   file node for opened device.
 * @cmd     ioctl type from upper layer.
 * @arg     ioctl arg from upper layer.
 *
 * NFC and ESE Device power control, based on the argument value
 *
 * Return: -ENOIOCTLCMD if arg is not supported, 0 or other in any other case
 */
long nfc_dev_ioctl(struct file *pfile, unsigned int cmd, unsigned long arg)
{
	int ret = 0;
	struct nfc_dev *nfc_dev = pfile->private_data;

	if (!nfc_dev)
		return -ENODEV;

	pr_debug("%s: cmd = %x arg = %zx\n", __func__, cmd, arg);
	if (cmd == NFC_SET_PWR) {
		ret = nfc_ioctl_power_states(nfc_dev, arg);
	} else {
		pr_err("%s: bad cmd %lu\n", __func__, arg);
		ret = -ENOIOCTLCMD;
	}
	return ret;
}

int nfc_dev_open(struct inode *inode, struct file *filp)
{
	struct nfc_dev *nfc_dev =
		container_of(inode->i_cdev, struct nfc_dev, c_dev);

	pr_debug("%s: %d, %d\n", __func__, imajor(inode), iminor(inode));

	mutex_lock(&nfc_dev->dev_ref_mutex);

	filp->private_data = nfc_dev;

	if (nfc_dev->dev_ref_count == 0) {
		set_valid_gpio(nfc_dev->configs.gpio.dwl_req, 0);

		nfc_dev->nfc_enable_intr(nfc_dev);
	}
	nfc_dev->dev_ref_count = nfc_dev->dev_ref_count + 1;
	mutex_unlock(&nfc_dev->dev_ref_mutex);
	return 0;
}

int nfc_dev_close(struct inode *inode, struct file *filp)
{
	struct nfc_dev *nfc_dev =
		container_of(inode->i_cdev, struct nfc_dev, c_dev);

	pr_debug("%s: %d, %d\n", __func__, imajor(inode), iminor(inode));
	mutex_lock(&nfc_dev->dev_ref_mutex);
	if (nfc_dev->dev_ref_count == 1) {
		nfc_dev->nfc_disable_intr(nfc_dev);
		set_valid_gpio(nfc_dev->configs.gpio.dwl_req, 0);
	}
	if (nfc_dev->dev_ref_count > 0)
		nfc_dev->dev_ref_count = nfc_dev->dev_ref_count - 1;
	filp->private_data = NULL;

	mutex_unlock(&nfc_dev->dev_ref_mutex);
	return 0;
}

int validate_nfc_state_nci(struct nfc_dev *nfc_dev)
{
	struct platform_gpio *nfc_gpio = &nfc_dev->configs.gpio;

	if (!gpiod_get_value(nfc_gpio->ven)) {
		pr_err("%s: ven low - nfcc powered off\n", __func__);
		return -ENODEV;
	}
	if (get_valid_gpio(nfc_gpio->dwl_req) == 1) {
		pr_err("%s: fw download in-progress\n", __func__);
		return -EBUSY;
	}
	if (nfc_dev->nfc_state != NFC_STATE_NCI) {
		pr_err("%s: fw download state\n", __func__);
		return -EBUSY;
	}
	return 0;
}
