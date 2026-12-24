#!/bin/sh
# Runs as root on every boot of the panel (see README). Leaves the stock app alone and adds a network interface and SSH.
#
# Pack it together with the modules, a static ARMv5 dropbear and your public key:
#   tar czf update.tar.gz autorun.sh usbnet.ko cdc_ether.ko cdc-acm.ko dropbearmulti authorized_keys
# and copy update.tar.gz to a FAT formatted SD card. Next to it, a file "net.conf":
#   IP=192.0.2.50
#   MASK=255.255.255.0
#   GW=192.0.2.1
#
# The script has to return quickly, the boot waits for it. The card is unmounted and /update is emptied right afterwards,
# so everything that is needed later is copied to RAM first. /tmp is flash on this panel, hence the tmpfs.
SRC=$(cd "$(dirname "$0")" && pwd); W=/tmp/net
SD=$(awk '$3=="vfat"{print $2; exit}' /proc/mounts)
mkdir -p $W; grep -q " $W tmpfs" /proc/mounts || mount -t tmpfs -o size=12m tmpfs $W
cp $SRC/*.ko $SRC/dropbearmulti $SRC/authorized_keys $W/; chmod 755 $W/dropbearmulti
[ -f "$SD/net.conf" ] || { echo "no net.conf on the card" > "$SD/autorun.log"; exit 0; }
tr -d '\r' < "$SD/net.conf" > $W/net.conf; . $W/net.conf

{ for m in cdc-acm usbnet cdc_ether; do insmod $W/$m.ko && echo "$m ok"; done; } > "$SD/autorun.log" 2>&1

# static address, set again whenever the USB device comes back
( while :; do
    if [ -e /sys/class/net/eth1 ]; then
      ifconfig eth0 down 2>/dev/null                       # built in, but there is no PHY on the board
      ifconfig eth1 | grep -q "addr:$IP " || ifconfig eth1 $IP netmask $MASK up
      route -n | grep -q '^0\.0\.0\.0 ' || route add default gw $GW
    fi
    sleep 5
  done ) </dev/null >/dev/null 2>&1 &

# dropbear refuses keys while /root is writable for everybody, which it is. A tmpfs on top avoids touching the flash.
# /root/.profile starts the stock app, so it has to be there as well.
if ! grep -q " /root tmpfs" /proc/mounts; then
  cp /root/.profile $W/profile
  mount -t tmpfs -o size=1m tmpfs /root && cp $W/profile /root/.profile
fi
mkdir -p /root/.ssh; cp $W/authorized_keys /root/.ssh/; chmod 700 /root /root/.ssh; chmod 600 /root/.ssh/authorized_keys
[ -f "$SD/dropbear_hostkey" ] || $W/dropbearmulti dropbearkey -t ed25519 -f "$SD/dropbear_hostkey" >/dev/null 2>&1
cp "$SD/dropbear_hostkey" $W/hostkey; chmod 600 $W/hostkey
grep -q devpts /proc/mounts || mount -t devpts devpts /dev/pts
$W/dropbearmulti dropbear -s -r $W/hostkey -p 22           # -s: keys only, no passwords
sync
exit 0
