# Hardware

Model `ASI10-HA`, seen on two devices. Everything here was read from the boards or from the running system unless it says otherwise.

## Boards

| Board | Marking | Parts |
|---|---|---|
| CPU module | `PCB-TI-PLATFORM-CORE-V1.30`, 2017-07-19 | DM365ZCE21, 128 MB DDR2, NAND 29F2G08ABAEA, ADV7180, crystals 24.000 and 28.636 MHz |
| Main board | `ASI10-HA MAIN V1.30`, 2016-10-25 | SD slot, CX20707 (audio codec), SGM4872 (speaker amplifier), SGM8062 (microphone), PIC16F1936, rotary coding switches, connectors COM1 to COM3 |
| Bus board | `ABB BLUE 3.0H1` | STM32F100RCT6 and the transceiver for free@home |

## Connectors on the main board

| Name | Pins | Purpose |
|---|---|---|
| COM1 | GND RXD TXD 3V3 | Boot messages of UBL and U-Boot at 115200 8N1. I never got input through to the panel. |
| COM2 | CTL PGC GND PGD 3V3 VPP | Programming port of the PIC16F1936 |
| COM3 | 3V3 TXD RXD A1-A3 B0-B2 GND | Serial port and key matrix |
| CON11 | GND SCL SDA NC | I2C |
| CON6 | not populated | Only 3.3 V, **not** USB, although it looks like a good candidate |

## Test points

All of them are on the CPU module.

![USB test points](../images/usb-test-points.jpg)

| Test point | Signal |
|---|---|
| TP67 | USB D+ |
| TP68 | USB D- |
| TP51 | GND |
| TP15, TP16 | 5 V, use one of these to power a USB device |
| TP65 or TP66 (the labels look alike) | also measured as 5 V, but it breaks down under load |
| TP19 / TP18 / TP17 | 3.3 V / 1.8 V / 1.2 V |
| TP53, TP55, TP56, TP64 | GND |

## I2C

| Address | Device |
|---|---|
| 0x14 | CX20707 |
| 0x21 | unknown, maybe the ADV7180 |
| 0x48 | TSC2007 touch controller |
| 0x56 | RV-3029-C2 clock |

## Device files

| File | What |
|---|---|
| `/dev/fb0` | Display, 800 x 480, 32 bit XRGB |
| `/dev/input/event0` | Touch: raw `ABS_X`/`ABS_Y` and `BTN_TOUCH`. Calibrate yourself, both axes run backwards. The bezel keys come from here too: 1 mute, 3 handset, 6 settings, 7 light, 11 camera |
| `/dev/video0` | Door camera, V4L2, interlaced UYVY. 688 x 568 while it rings, 688 x 464 when the camera is opened by hand |
| `/dev/dsp`, `/dev/mixer` | OSS. The codec runs with 16000 samples per second in mono, in both directions, even if the driver confirms stereo or 8000 Hz |
| `/dev/cx20707` | Volume and routing of the audio codec |
| `/dev/davinci_pwm0` | Backlight. ioctl `3` with a pointer to the pulse width, 90 (dark) to 1140 (bright) |
| `/dev/misc_control` | GPIOs, see below |
| `/dev/watchdog` | Write something every few seconds |
| `/dev/ttyS0` | free@home, 57600 8E1 |
| `/dev/ttyS1` | Door bus, 19200 8N1 |

ioctls of `/dev/misc_control`, each with a pointer to an `int`:

| Number | Meaning |
|---|---|
| `0xaf04`, `0xaf05` | Display and its light on or off |
| `0xaf07` | Picture path of the door camera |
| `0xaf08` | Sound path to the door |
| `0xaf0d` | Speaker amplifier |
| `0xaf16` | Light of the bezel keys: `0x77` on, `0x70` off |

## Camera

The picture is analogue and comes over the bus. If `/dev/video0` is opened before the outdoor station delivers a signal, the decoder repeats one line over the whole picture. Closing and opening it again helps.

The outdoor station can only serve one connection. If the app is killed while the camera is on, the station stays busy for about two minutes. It is not made for a permanent stream.

The CPU is slow (108 BogoMIPS). Converting and scaling the picture in plain C is possible, but it needs some care.

## Traps

 * `/tmp` is on the NAND, only what you mount yourself is RAM.
 * `tail` on files in `/proc` never ends with this BusyBox. Use `sed -n` or `grep`.
 * `/root` is writable for everybody, so dropbear refuses the keys in it.
 * Without a bus the stock app start fails and the panel reboots again and again. On the bench, feed the watchdog and stop `system_detect` and the app from your `autorun.sh`.
 * The stock app and your software cannot use the serial ports at the same time.
