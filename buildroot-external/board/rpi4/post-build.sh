#!/bin/sh
# Passt das Root-Dateisystem an einen read-only-Betrieb an.
set -e
TARGET_DIR="$1"

mkdir -p "${TARGET_DIR}/data" "${TARGET_DIR}/media" "${TARGET_DIR}/boot"

# Schreibbare Orte -> /run (tmpfs) bzw. /data (persistente Partition)
ln -sfn /run/ralliart/asound.conf "${TARGET_DIR}/etc/asound.conf"
ln -sfn /run/ralliart/hostapd.conf "${TARGET_DIR}/etc/hostapd.conf"
# BT-Kopplungen: /data/bluetooth wird zur Laufzeit auf /var/lib/bluetooth
# eingehängt (S05data). Kein Symlink, sonst scheitert ein Neubau von BlueZ.
[ -L "${TARGET_DIR}/var/lib/bluetooth" ] && rm -f "${TARGET_DIR}/var/lib/bluetooth"
mkdir -p "${TARGET_DIR}/var/lib/bluetooth"
# SSH-Hostschlüssel dauerhaft (sonst neuer Schlüssel bei jedem Start)
rm -rf "${TARGET_DIR}/etc/dropbear"
ln -sfn /data/dropbear "${TARGET_DIR}/etc/dropbear"

# Init-Skripte von Paketen, die wir durch eigene ersetzen
rm -f "${TARGET_DIR}"/etc/init.d/S80dnsmasq
for f in "${TARGET_DIR}"/etc/init.d/S*bluealsa*; do
	[ -e "$f" ] && rm -f "$f"
done
# Netzwerk: lo per ifupdown, eth0 per DHCP im Hintergrund (S41ethdhcp).

# Reste früherer Versionen aus dem Zielverzeichnis entfernen (USB-Musik, Schriften)
rm -f "${TARGET_DIR}/etc/udev/rules.d/90-ralliart-usb.rules" "${TARGET_DIR}/usr/libexec/ralliart/usb-mount"
rm -rf "${TARGET_DIR}/usr/share/fonts/ralliart"
rm -f "${TARGET_DIR}/etc/init.d/S41landhcp"
# Nicht benötigt (schnellerer Start)
rm -f "${TARGET_DIR}/etc/init.d/S50crond"

# Ausfuehrbar machen (Windows-Checkouts verlieren das x-Bit)
chmod 0755 "${TARGET_DIR}"/etc/init.d/S* "${TARGET_DIR}"/usr/libexec/ralliart/* 2>/dev/null || true
