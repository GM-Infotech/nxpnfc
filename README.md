# nxpnfc

PN7160 NFC Open Source Kernel mode driver supporting both I²C and SPI interfaces

## This Fork

This is a fork of the original [NXP nxpnfc driver](https://github.com/NXPNFCLinux/nxpnfc) with compatibility
fixes for modern Linux kernels. The original driver targets older kernel APIs that have since been deprecated
and removed — most significantly the legacy integer-based GPIO API and several driver callback signature changes.

The fork has been tested on a Raspberry Pi running kernel 6.12. It should compile and work on any kernel 6.3
or later. See [PORTING.md](PORTING.md) for a detailed description of all changes made.

### Kernel compatibility

| Kernel version | Compatible |
| --- | --- |
| < 5.18 | Use upstream driver |
| 5.18 – 6.2 | Should work, not tested |
| 6.3+ | This branch required |
| **6.12 on Raspberry Pi** | ✓ Tested |
