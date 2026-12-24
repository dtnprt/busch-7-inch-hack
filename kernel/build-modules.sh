#!/bin/bash
# Builds usbnet.ko, cdc_ether.ko and cdc-acm.ko for the panel's kernel (2.6.18_pro500), in a Debian stretch container.
#
#   git clone https://github.com/pamsimochen/acs1910            (its ti-davinci folder is the source tree)
#   zcat /proc/config.gz > panel.config                         (on the panel)
#   ./build-modules.sh acs1910/ti-davinci panel.config out
#
# The tree matters. Another public DaVinci tree has one field more in struct net_device: its modules load without
# complaint, but the network interface comes up with a garbage type and MAC address and never moves a packet.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
[ $# = 3 ] || { sed -n '2,7p' "$0"; exit 1; }
TREE=$(cd "$1" && pwd); CONFIG=$(realpath "$2"); mkdir -p "$3"; OUT=$(cd "$3" && pwd)
WORK=$(mktemp -d); trap 'rm -rf "$WORK"' EXIT
cp -r "$TREE" "$WORK/src"; mkdir "$WORK/obj"
patch -d "$WORK/src" -p1 < "$HERE/build-fixes.patch"
echo "-davinci_evm-arm_v5t_le" > "$WORK/src/localversion-mvl"
grep -vE 'CONFIG_(LOCALVERSION|LOCALVERSION_AUTO|MODVERSIONS|USB_ACM|USB_USBNET|USB_NET_CDCETHER)[ =]' "$CONFIG" > "$WORK/obj/.config"
cat >> "$WORK/obj/.config" <<'C'
CONFIG_LOCALVERSION="-g2dad1299"
# CONFIG_LOCALVERSION_AUTO is not set
# CONFIG_MODVERSIONS is not set
CONFIG_USB_ACM=m
CONFIG_USB_USBNET=m
CONFIG_USB_NET_CDCETHER=m
C
cat > "$WORK/inside.sh" <<'C'
set -e
echo "deb http://archive.debian.org/debian stretch main" > /etc/apt/sources.list
apt-get -qq -o Acquire::Check-Valid-Until=false update
DEBIAN_FRONTEND=noninteractive apt-get -qq install -y --no-install-recommends --allow-unauthenticated build-essential gcc-arm-linux-gnueabi >/dev/null
# Debian's gcc builds position independent code by default; the old module loader cannot resolve _GLOBAL_OFFSET_TABLE_
printf '#!/bin/sh\nexec arm-linux-gnueabi-gcc -fno-pic -fno-pie "$@"\n' > /usr/local/bin/armcc; chmod +x /usr/local/bin/armcc
cd /work/src; MK="make ARCH=arm CROSS_COMPILE=arm-linux-gnueabi- CC=armcc"
$MK mrproper; rm -f include/asm; MK="$MK O=/work/obj"
yes '' | $MK oldconfig >/dev/null; $MK modules_prepare; mkdir -p /work/obj/.tmp_versions
$MK drivers/usb/net/usbnet.ko drivers/usb/net/cdc_ether.ko drivers/usb/class/cdc-acm.ko
! arm-linux-gnueabi-nm /work/obj/drivers/usb/net/usbnet.ko | grep GLOBAL_OFFSET
C
podman run --rm --network host -v "$WORK:/work:Z" docker.io/debian/eol:stretch bash /work/inside.sh > "$OUT/build.log" 2>&1 || { tail -30 "$OUT/build.log"; exit 1; }
WANT="2.6.18_pro500-davinci_evm-arm_v5t_le-g2dad1299 preempt mod_unload ARMv5 gcc-4.2"
for m in net/usbnet net/cdc_ether class/cdc-acm; do
  f="$OUT/$(basename $m).ko"; cp "$WORK/obj/drivers/usb/$m.ko" "$f"
  sed -i 's/ARMv5 gcc-6\.3/ARMv5 gcc-4.2/' "$f"             # same length; the loader compares this string
  grep -qaF "vermagic=$WANT" "$f" || { echo "$f: wrong vermagic: $(grep -ao 'vermagic=[ -~]*' "$f")"; exit 1; }
  echo "ok $f"
done
