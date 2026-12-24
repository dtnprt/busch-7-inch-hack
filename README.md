# Busch-Jaeger 7" Panel Hack

Root shell, network and custom software on the 7 inch Busch-Jaeger / ABB Welcome and free@home indoor panel. No soldering on the flash, no modified firmware: pull the SD card and the panel is stock again.

https://github.com/dtnprt/busch-7-inch-hack

![Doom on the panel](https://raw.githubusercontent.com/dtnprt/busch-7-inch-hack/main/images/doom.jpg)

## But why?

The panel hangs on the wall next to the front door, has a nice 7 inch touch screen, a camera picture from the door, a microphone and a speaker. And it is completely isolated: no Wi-Fi, no Ethernet, only the two-wire bus. Inside is a small Linux computer that would like to do more. And yes, it runs Doom.

## Good to know first

 * This is about **one model**: `ASI10-HA`, main board `ASI10-HA MAIN V1.30`, app version 1.56. Others may look the same and be different inside.
 * It is a hobby project, not affiliated with Busch-Jaeger or ABB. You do this at your own risk, and your warranty is probably gone after opening the case.
 * The panel is part of a door entry system. Disconnect it from the bus before you solder, and think about who can reach a door panel that is suddenly on your network.
 * The telegram for the door opener is left out here on purpose. The door bus also ends at the outdoor station, outside of the house.

## What is inside?

 * TI DM365 (ARM926EJ-S, ARMv5TE), 128 MB DDR2, 256 MB NAND (Micron 29F2G08ABAEA) on a plug-in CPU module
 * U-Boot 1.3.4, Linux `2.6.18_pro500` (MontaVista), BusyBox 1.1.2, root file system on yaffs2
 * 800 x 480 display, resistive touch (TSC2007)
 * ADV7180 video decoder: the door camera is an analogue signal on the bus
 * CX20707 audio codec with a class D amplifier
 * STM32F100 with an ABB transceiver for free@home, on its own small board

![CPU module and main board](https://raw.githubusercontent.com/dtnprt/busch-7-inch-hack/main/images/cpu-module.jpg)

More about boards, connectors and device files: [docs/hardware.md](https://github.com/dtnprt/busch-7-inch-hack/blob/main/docs/hardware.md)

## Step 1: Root via SD card

The panel does the hard part for us. On every boot `/etc/init.d/__checkforupdate.sh` looks at the first two partitions of the SD card. If there is an `update.tar.gz`, it is unpacked to `/update`, and the `autorun.sh` in it is executed. As root, without any signature.

This has nothing to do with the official firmware update from the settings menu, which wants a complete `.img` file. **Do not press that button** for this.

To try it, put this `autorun.sh` into an archive with `tar czf update.tar.gz autorun.sh` and copy it to a FAT formatted card:

```
#!/bin/sh
SD=$(awk '$3=="vfat"{print $2; exit}' /proc/mounts)
{ uname -a; cat /proc/mtd; cat /proc/modules; dmesg; } > $SD/hello.txt 2>&1
sync
```

Boot the panel, wait a minute, read `hello.txt` on the PC.

What you have to know:

 * The script runs on **every** boot as long as the file is on the card. The way back is always the same: remove the card.
 * The boot waits for the script. Start long-running things in the background and return.
 * The card is unmounted and `/update` is emptied when the script returns. Copy to RAM what you need later.
 * `/tmp` is **not** RAM, it is on the flash. Mount your own tmpfs before you write logs.
 * The app is started by `/root/.profile` through an automatic login on tty3, not by `rcS`.

## Step 2: Network via USB

The kernel has an `eth0`, but there is no Ethernet chip on the board. What does exist is USB: the controller of the DM365 runs in host mode and is loaded by the stock firmware. There is just no connector. The signals are on test points on the CPU module, in the lower test point fields:

```
TP15 or TP16   VBUS (+5V)
TP67           D+
TP68           D-
TP51           GND
```

![USB test points on the CPU module](https://raw.githubusercontent.com/dtnprt/busch-7-inch-hack/main/images/usb-test-points.jpg)

Measure before you solder. There is another 5 V point in the left field, but its voltage collapsed under load. Take TP15 or TP16 for the power. If nothing shows up in `dmesg`, swap D+ and D-. I had them the wrong way round at first.

An ESP32-S3 board connected there acts as a USB network card (CDC-ECM) and passes the frames on to the Wi-Fi. It gets its power from the panel. The panel uses the MAC address of the ESP, so the access point sees only one device.

 * Firmware for the ESP32-S3: [esp32s3-ecm-bridge](https://github.com/dtnprt/busch-7-inch-hack/tree/main/esp32s3-ecm-bridge) (PlatformIO: enter your Wi-Fi in `src/wifi_creds.h`, then `pio run -t upload`)
 * The stock kernel has no drivers for that. [kernel/build-modules.sh](https://github.com/dtnprt/busch-7-inch-hack/blob/main/kernel/build-modules.sh) builds `usbnet.ko`, `cdc_ether.ko` and `cdc-acm.ko`, which load into the running stock kernel.
 * [sdcard/autorun.sh](https://github.com/dtnprt/busch-7-inch-hack/blob/main/sdcard/autorun.sh) loads them, sets a static address and starts an SSH server that only accepts keys.

Finding the right kernel source took the longest. The full story and all the traps: [docs/usb-network.md](https://github.com/dtnprt/busch-7-inch-hack/blob/main/docs/usb-network.md)

The metal and the electronics around the ESP are bad for the Wi-Fi. Try several positions with the antenna facing outwards, or take a board with a connector for an external antenna.

## Step 3: Make a backup

As soon as you have SSH, save the flash before you play with anything else. The partitions are in `/proc/mtd`:

```
mtd0  ubl          1.625 MB
mtd1  params       1.25 MB
mtd2  uboot        1.625 MB
mtd3  logo         1.375 MB
mtd4  kernel       3 MB
mtd5  filesystem   88 MB
mtd6  userdata     151 MB
mtd7  protected    128 KB
mtd8  update       6 MB
```

Do not use `nanddump -n` for that, it reads without error correction. Nothing in this project writes to these partitions with flash tools.

## Step 4: Your own software

Everything is reachable through ordinary device files:

 * **Display:** `/dev/fb0`, 800 x 480, 32 bit XRGB. Just map it and draw.
 * **Touch and keys:** `/dev/input/event0`. The keys on the bezel arrive there as well, not on the keypad device.
 * **Camera:** `/dev/video0` (V4L2), interlaced UYVY
 * **Sound:** `/dev/dsp` (OSS), 16 kHz, mono
 * **Door bus:** `/dev/ttyS1`, 19200 8N1
 * **free@home:** `/dev/ttyS0`, 57600 8E1

Static binaries are the easiest way, for example with a musl toolchain for ARMv5:

```
arm-linux-musleabi-gcc -O2 -static -no-pie -fno-pie -march=armv5te -o hello hello.c
```

If you stop the stock app, there are two things to take care of:

 * **Feed the watchdog.** Somebody has to write to `/dev/watchdog` every few seconds, otherwise the panel reboots.
 * **Do not start `system_detect` by hand.** It normally starts the app, but it also contains commands that delete the user data. Start `DM365_AllegroIndoor_debug` directly to get the stock app back.

## The two buses

Both protocols are decoded to a large extent: framing, checksums, ringing, camera, and most of the free@home data points. Everything is in [docs/protocols.md](https://github.com/dtnprt/busch-7-inch-hack/blob/main/docs/protocols.md), and [tools/frames.py](https://github.com/dtnprt/busch-7-inch-hack/blob/main/tools/frames.py) decodes captures of both.

The simplest way to listen is a small `LD_PRELOAD` library that wraps `read()` and `write()` of the stock app and logs everything that belongs to `/dev/ttyS*`. No hardware needed.

## Images

Before the network worked, a small status screen drawn straight into the framebuffer was the best debugging tool:

![Status screen on the panel](https://raw.githubusercontent.com/dtnprt/busch-7-inch-hack/main/images/status-screen.jpg)

Pictures of the wiring will follow.

## License

Public domain ([Unlicense](https://github.com/dtnprt/busch-7-inch-hack/blob/main/LICENSE)), with two exceptions: `tinyusb_net.c` and `tinyusb_net.h` are adapted from Espressif (Apache 2.0), and `kernel/build-fixes.patch` belongs to the Linux kernel (GPL 2.0). There is no firmware and no other file from the manufacturer in this repository. All names and trademarks belong to their owners.

[![datenpir.at](https://raw.githubusercontent.com/dtnprt/busch-7-inch-hack/main/images/datenpirat-monokai.png)](https://datenpir.at)
