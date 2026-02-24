# Porting Notes — Modern Kernel Compatibility

**Branch:** `kernel-6.4-compat`  
**Tested on:** Raspberry Pi, kernel 6.12 (armv7l)  
**Minimum kernel:** 6.3 (see per-change notes for exact breakpoints)

This document describes all changes made from the upstream NXP driver to achieve compatibility with
modern Linux kernels.

---

## 1. GPIO API migration — `common.c`, `common.h`

**Kernel breakpoint:** 6.6 mainline (legacy API absent from Raspberry Pi 6.12 kernel)

The driver originally used the legacy integer-based GPIO API, pulling in `<linux/gpio.h>` and
`<linux/of_gpio.h>`. This API was deprecated in kernel 5.x and is absent from the Raspberry Pi
6.12 kernel build entirely.

All GPIO handling has been migrated to the kernel gpiod descriptor API (`<linux/gpio/consumer.h>`),
where GPIOs are represented as opaque `struct gpio_desc *` descriptors rather than plain integers.
The `devm_` prefixed variants are used throughout so that descriptor lifetime is tied to the device
and cleanup is automatic — `gpio_free_all()` is no longer needed for the descriptor itself, though
the function is retained to keep the call sites in the probe error path readable.

### `struct platform_gpio` — `common.h`

The three members changed from `unsigned int` to `struct gpio_desc *`:

```c
/* Before */
struct platform_gpio {
    unsigned int irq;
    unsigned int ven;
    unsigned int dwl_req;
};

/* After */
struct platform_gpio {
    struct gpio_desc *irq;
    struct gpio_desc *ven;
    struct gpio_desc *dwl_req;
};
```

### `nfc_parse_dt()` — `common.c`

`of_get_named_gpio()` is replaced with `devm_gpiod_get()`. The function now returns a descriptor
directly with the correct direction configured, rather than returning an integer that is later
passed to `configure_gpio()`.

`devm_gpiod_get(dev, con_id, flags)` looks up the DT property `{con_id}-gpios`. The original
property names (`nxp,nxpnfc-irq` etc.) are therefore renamed to follow this convention, and the
`DTS_*_GPIO_STR` defines in `common.h` are updated accordingly:

| Old DT property | New DT property | `DTS_*_GPIO_STR` define |
|---|---|---|
| `nxp,nxpnfc-irq` | `irq-gpios` | `"irq"` |
| `nxp,nxpnfc-ven` | `ven-gpios` | `"ven"` |
| `nxp,nxpnfc-fw-dwnld` | `fw-dwnld-gpios` | `"fw-dwnld"` |

```c
/* Before */
nfc_gpio->irq = of_get_named_gpio(np, DTS_IRQ_GPIO_STR, 0);
if (!gpio_is_valid(nfc_gpio->irq)) { ... }

/* After */
nfc_gpio->irq = devm_gpiod_get(dev, "irq", GPIOD_IN);
if (IS_ERR(nfc_gpio->irq)) { ... }
```

### `configure_gpio()` — `common.c`

The function previously called `gpio_request()`, `gpio_direction_output/input()`, and
`gpio_to_irq()` against integer GPIO numbers. With descriptor-based allocation handled in
`nfc_parse_dt()`, `configure_gpio()` is simplified to just set direction and return the IRQ
number for the interrupt line:

```c
/* Before */
ret = gpio_request(gpio, "nfc_gpio");
ret = gpio_direction_output(gpio, value);
ret = gpio_to_irq(gpio);

/* After */
ret = gpiod_direction_output(desc, value);
ret = gpiod_to_irq(desc);
```

### `set_valid_gpio()`, `get_valid_gpio()`, `gpio_set_ven()`, `validate_nfc_state_nci()` — `common.c`

All `gpio_set_value()` / `gpio_get_value()` calls are replaced with their descriptor equivalents.
Validity checks change from `gpio_is_valid(int)` to `!IS_ERR_OR_NULL(struct gpio_desc *)`:

```c
/* Before */
gpio_set_value(gpio, value);
gpio_get_value(gpio);

/* After */
gpiod_set_value(desc, value);
gpiod_get_value(desc);
```

### `gpio_free_all()` — `common.c`

GPIO descriptors obtained via `devm_gpiod_get()` are released automatically when the device is
unbound. The explicit `gpio_free()` calls are removed. The function body becomes a no-op but is
retained so the call sites in the SPI and I²C probe error paths do not need changing.

---

## 2. `class_create()` signature — `common.c`

**Kernel breakpoint:** 6.4

The `THIS_MODULE` argument was removed from `class_create()` in kernel 6.4. Passing it on 6.4+
is a hard compile error.

```c
/* Before */
nfc_dev->nfc_class = class_create(THIS_MODULE, classname);

/* After */
nfc_dev->nfc_class = class_create(classname);
```

---

## 3. SPI `remove()` return type — `spi_drv.c`, `spi_drv.h`

**Kernel breakpoint:** 5.18

The `spi_driver.remove` callback return type changed from `int` to `void` in kernel 5.18. Returning
an integer no longer matches the expected function pointer type and will not compile.

```c
/* Before */
int nfc_spi_dev_remove(struct spi_device *client);

/* After */
void nfc_spi_dev_remove(struct spi_device *client);
```

The `ret` variable and its associated error returns inside the function body are removed accordingly.
The `-ENODEV` and `-EBUSY` early exit paths become plain `return` statements after logging the error.

---

## 4. I²C `probe()` signature — `i2c_drv.c`, `i2c_drv.h`

**Kernel breakpoint:** 6.3

The two-argument form of `i2c_driver.probe` (carrying `const struct i2c_device_id *id`) was removed
in kernel 6.3 following its deprecation in 6.1. The `id` parameter is unused in this driver.

```c
/* Before */
int nfc_i2c_dev_probe(struct i2c_client *client,
                      const struct i2c_device_id *id);

/* After */
int nfc_i2c_dev_probe(struct i2c_client *client);
```

---

## 5. NULL IRQ name in `request_irq()` — `spi_drv.c`

**Type:** Bug fix (runtime NULL dereference)

In `nfc_spi_dev_probe()`, `request_irq()` was called with `spi_dev->device.name` as the IRQ
name string. `spi_dev->device` is a `struct miscdevice` that is never initialised or registered
anywhere in the SPI driver, so its `name` field is `NULL`. This causes either a NULL dereference
or a blank/garbage entry in `/proc/interrupts`.

```c
/* Before */
ret = request_irq(client->irq, spi_irq_handler, IRQF_TRIGGER_HIGH,
                  spi_dev->device.name, nfc_dev);

/* After */
ret = request_irq(client->irq, spi_irq_handler, IRQF_TRIGGER_HIGH,
                  NFC_DEV_ID, nfc_dev);
```
