#!/usr/bin/env bash
# Flashes a UF2 to the Modxo on USB, without its BOOT button: modxo_flash.sh FILE.uf2
# Opening its serial port at 1200 baud switches the running firmware to the bootloader.
set -e
serial() { ls /dev/serial/by-id/usb-Raspberry_Pi_Pico_*-if00 2>/dev/null || true; }
dev=$(serial)
if [ -n "$dev" ]; then # else it is in the bootloader already
    [ "$(echo "$dev" | wc -l)" = 1 ] || { echo "more than one Pico"; exit 1; }
    stty -F "$dev" 1200 || true
fi
part=
for i in $(seq 20); do
    sleep 0.5
    disk=$(lsblk -Sno PATH,VENDOR,MODEL | awk '$2 == "RPI" && $3 == "RP2" { print $1 }')
    [ -n "$disk" ] && [ -b "${disk}1" ] && part=${disk}1 && break
done
[ -n "$part" ] || { echo "no bootloader drive"; exit 1; }
for i in $(seq 8); do # udisks needs a moment
    dir=$(lsblk -no MOUNTPOINT "$part" | head -1)
    [ -n "$dir" ] && break
    udisksctl mount --no-user-interaction -b "$part" 2>/dev/null || true
    sleep 1
done
grep -q RPI-RP2 "$dir/INFO_UF2.TXT"
cp "$1" "$dir/"
sync
for i in $(seq 20); do
    sleep 0.5
    [ -n "$(serial)" ] && echo flashed && exit 0
done
echo "did not come back on USB"
exit 1
