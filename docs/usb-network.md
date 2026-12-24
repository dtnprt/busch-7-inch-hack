# Network over USB

The DM365 has a USB controller (musb), and the stock firmware loads `usbcore` and `musb_hdrc` in host mode on every boot. It also loads `usbserial` and `pl2303`, so somebody at the factory probably used a serial adapter. Everything else has to be added as a module.

## The kernel modules

The kernel is `2.6.18_pro500-davinci_evm-arm_v5t_le-g2dad1299`, built with GCC 4.2. The module loader compares this string:

```
2.6.18_pro500-davinci_evm-arm_v5t_le-g2dad1299 preempt mod_unload ARMv5 gcc-4.2
```

The configuration is in the running kernel: `zcat /proc/config.gz`. The source is not published for this panel as far as I know, but similar DaVinci trees are. `kernel/build-modules.sh` does the whole build in a container. These were the traps:

**1. The wrong source tree looks right.** My first modules came from another public DaVinci tree. They loaded, the interface appeared, and nothing worked: `Link encap:UNSPEC`, garbage flags, garbage MAC address, no packets. In that tree `struct net_device` has one more pointer (`get_wireless_stats`), so every field after it was off by four bytes. With `ti-davinci` from [pamsimochen/acs1910](https://github.com/pamsimochen/acs1910) it worked right away. I lost a lot of time blaming the DMA of the USB controller, which is fine.

**2. `Unknown symbol _GLOBAL_OFFSET_TABLE_`.** Newer compilers build position independent code by default. The old loader cannot handle that: `-fno-pic -fno-pie`.

**3. The compiler version is part of the check.** I build with GCC 6.3 and change `gcc-6.3` to `gcc-4.2` in the finished file. Both have the same length.

**4. Symbol versions.** `CONFIG_MODVERSIONS` is switched off for the build. The kernel then says `No versions for exported symbols. Tainting kernel.` and loads the modules anyway.

Load order: `usbnet.ko`, then `cdc_ether.ko`. `cdc-acm.ko` stands alone and is only needed for serial devices.

## The ESP32-S3

`esp32s3-ecm-bridge` is a transparent bridge between USB and Wi-Fi. It has no IP address of its own.

 * It has to be **CDC-ECM**. The old kernel does not know NCM, and the network part of `esp_tinyusb` only does NCM. The descriptors and a small adapted driver are part of the project.
 * The panel gets the MAC address of the ESP through the USB descriptor. Most access points only accept frames from the address that is logged in.
 * After flashing with BOOT and RESET, the ESP may stay in download mode. A watchdog reset helps (`board_upload.after_reset = watchdog-reset`), or press RESET.
 * As soon as the firmware runs, the serial port is gone. Hold BOOT and press RESET to flash again.

A quick test without the panel: plug the ESP into a Linux PC. It should show up as a network card and get an address from your router.

## On the panel

`dmesg` should show a new `eth1`. `sdcard/autorun.sh` sets the address.

I use a static address. In early tests `udhcpc` and `arping` crashed the kernel with `scheduling while atomic`. That was with the wrong modules, and later `udhcpc` got an address once without a crash, but I did not look any further.

## Serial console instead of network

An ESP32-C3 on its built-in USB port also works as a serial device. This was my way in before the network worked: `cdc-acm.ko`, a shell on `/dev/ttyACM0`, and a small firmware that connects the port to a TCP socket. The old driver does not recognise the ESP32-C3 by itself, but you can tell it:

```
echo "303a 1001" > /sys/bus/usb/drivers/cdc_acm/new_id
mknod /dev/ttyACM0 c 166 0
sh -i <>/dev/ttyACM0 >&0 2>&1 &
```
