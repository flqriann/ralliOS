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

# Init-Skripte von Paketen, die wir durch eigene ersetzen oder hinter den UI-Start (S08ralliart) schieben
rm -f "${TARGET_DIR}"/etc/init.d/S80dnsmasq
rm -f "${TARGET_DIR}"/etc/init.d/S10udev
rm -f "${TARGET_DIR}"/etc/init.d/S32ralliart
rm -f "${TARGET_DIR}"/etc/init.d/S02watchdog
for f in "${TARGET_DIR}"/etc/init.d/S*bluealsa*; do
	[ -e "$f" ] && rm -f "$f"
done
# System-D-Bus direkt vor S08ralliart starten (~30 ms)
if [ -f "${TARGET_DIR}/etc/init.d/S30dbus-daemon" ]; then
	mv -f "${TARGET_DIR}/etc/init.d/S30dbus-daemon" "${TARGET_DIR}/etc/init.d/S06dbus-daemon"
fi
# Nicht-kritische Systemdienste hinter den UI-Start (S08ralliart) verschieben -> schnelleres erstes Bild
for pair in \
	"S01seedrng:S20seedrng" \
	"S01syslogd:S20syslogd" \
	"S02klogd:S21klogd" \
	"S02sysctl:S21sysctl" \
	"S05avahi-setup.sh:S25avahi-setup.sh"; do
	src="${pair%%:*}"
	dst="${pair#*:}"
	if [ -f "${TARGET_DIR}/etc/init.d/${src}" ]; then
		mv -f "${TARGET_DIR}/etc/init.d/${src}" "${TARGET_DIR}/etc/init.d/${dst}"
	fi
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
