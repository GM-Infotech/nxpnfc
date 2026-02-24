# Device Tree Configuration — Raspberry Pi

This document explains how to add the `nxpnfc` device tree node for the PN7160 on a Raspberry Pi
and how to compile and install it as a device tree overlay.

The examples use BCM GPIO 23 (IRQ), 24 (VEN), 25 (FW_DWNLD), matching the default pin assignment
in the `libnfc-nci` HAL configuration.

> **Note on property names:** This driver fork renames the GPIO DT properties from the upstream
> `nxp,nxpnfc-*` names to the shorter `*-gpios` form required by the kernel gpiod descriptor API.
> If you are using an existing DT overlay written for the upstream driver, update the property names
> as shown in the table below.
>
> | Upstream property | This fork |
> |---|---|
> | `nxp,nxpnfc-irq` | `irq-gpios` |
> | `nxp,nxpnfc-ven` | `ven-gpios` |
> | `nxp,nxpnfc-fw-dwnld` | `fw-dwnld-gpios` |

---

## SPI

The PN7160 SPI interface connects to the Raspberry Pi's primary SPI bus (`spi0`).
The standard hardware pins for `spi0` are:

| Signal | BCM GPIO | Physical pin |
|---|---|---|
| MOSI | 10 | 19 |
| MISO | 9 | 21 |
| SCLK | 11 | 23 |
| CE0 (CS) | 8 | 24 |

Connect the PN7160 IRQ, VEN, and FW_DWNLD lines to any available GPIOs. This example uses
GPIO 23, 24, and 25 (physical pins 16, 18, 22).

### Overlay source — `nxpnfc-spi-overlay.dts`

```dts
/dts-v1/;
/plugin/;

#include <dt-bindings/gpio/gpio.h>

/ {
	compatible = "brcm,bcm2835";

	fragment@0 {
		target = <&spi0>;
		__overlay__ {
			status = "okay";
			#address-cells = <1>;
			#size-cells = <0>;

			nxpnfc: nxpnfc@0 {
				compatible = "nxp,nxpnfc";
				reg = <0>;                      /* CE0 chip select */
				irq-gpios     = <&gpio 23 GPIO_ACTIVE_HIGH>;
				ven-gpios     = <&gpio 24 GPIO_ACTIVE_HIGH>;
				fw-dwnld-gpios = <&gpio 25 GPIO_ACTIVE_HIGH>;
				spi-max-frequency = <7000000>;
			};
		};
	};
};
```

---

## I²C

The PN7160 I²C interface connects to the Raspberry Pi's primary I²C bus (`i2c1`).
The standard hardware pins for `i2c1` are:

| Signal | BCM GPIO | Physical pin |
|---|---|---|
| SDA | 2 | 3 |
| SCL | 3 | 5 |

The PN7160 default I²C address is `0x28`.

### Overlay source — `nxpnfc-i2c-overlay.dts`

```dts
/dts-v1/;
/plugin/;

#include <dt-bindings/gpio/gpio.h>

/ {
	compatible = "brcm,bcm2835";

	fragment@0 {
		target = <&i2c1>;
		__overlay__ {
			status = "okay";
			#address-cells = <1>;
			#size-cells = <0>;

			nxpnfc: nxpnfc@28 {
				compatible = "nxp,nxpnfc";
				reg = <0x28>;
				irq-gpios     = <&gpio 23 GPIO_ACTIVE_HIGH>;
				ven-gpios     = <&gpio 24 GPIO_ACTIVE_HIGH>;
				fw-dwnld-gpios = <&gpio 25 GPIO_ACTIVE_HIGH>;
			};
		};
	};
};
```

---

## Compiling and installing the overlay

Install the device tree compiler if not already present:

```bash
sudo apt install device-tree-compiler
```

Compile the overlay source to a binary blob:

```bash
# SPI
dtc -@ -I dts -O dtb -o nxpnfc-spi.dtbo nxpnfc-spi-overlay.dts

# I2C
dtc -@ -I dts -O dtb -o nxpnfc-i2c.dtbo nxpnfc-i2c-overlay.dts
```

The `-@` flag is required for overlays — it preserves the symbol table so the kernel can resolve
references like `&spi0` and `&gpio` against the base device tree at load time.

Copy the compiled blob to the overlays directory:

```bash
sudo cp nxpnfc-spi.dtbo /boot/firmware/overlays/
# or for I2C:
sudo cp nxpnfc-i2c.dtbo /boot/firmware/overlays/
```

> On older Raspberry Pi OS releases the boot partition may be at `/boot/` rather than
> `/boot/firmware/`. Check which path exists on your system.

---

## Enabling the overlay

Add the appropriate line to `/boot/firmware/config.txt`:

```ini
# SPI — also ensure SPI is enabled
dtparam=spi=on
dtoverlay=nxpnfc-spi

# I2C — also ensure I2C is enabled
dtparam=i2c_arm=on
dtoverlay=nxpnfc-i2c
```

Reboot to apply:

```bash
sudo reboot
```

---

## Verifying

After reboot, confirm the overlay was applied and the driver bound to the device:

```bash
# Check the overlay loaded without errors
sudo vclog --msg | grep nxpnfc

# Confirm the device node exists
ls -l /dev/nxpnfc

# Confirm the driver is bound (SPI example)
ls /sys/bus/spi/drivers/nxpnfc/
```

If the device node is absent, check the kernel log for probe errors:

```bash
dmesg | grep -i nxpnfc
```

---

## Raspberry Pi 5 note

On Raspberry Pi 5 the main GPIO controller moved from `/dev/gpiochip0` to `/dev/gpiochip4`.
The device tree `&gpio` reference still resolves correctly through the kernel, so the overlay
source above does not need to change. However, if you are also configuring the `libnfc-nci`
HAL alongside this driver, update `NXP_GPIO_CHIP_PATH` in `libnfc-nxp.conf` to
`/dev/gpiochip4`. See `conf/libnfc-nxp.conf` for details.
