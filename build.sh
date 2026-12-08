#!/usr/bin/env bash
# Ralliart Head Unit – Build-Helfer (Linux oder WSL2)
#
#   ./build.sh config      Buildroot holen + Konfiguration erzeugen
#   ./build.sh             komplettes SD-Karten-Image bauen
#   ./build.sh app         nur die Qt-App neu bauen (+ Image)
#   ./build.sh menuconfig  Buildroot-Menue
#   ./build.sh push        App per SSH (LAN-Kabel) auf den laufenden Pi kopieren
#
# Ergebnis: $WORK/output/images/sdcard.img
set -euo pipefail

BR_BRANCH=2025.02.x   # LTS; enthaelt Boost 1.83 (aasdk braucht io_service, < 1.87)
HERE="$(cd "$(dirname "$0")" && pwd)"
WORK="${WORK:-$HOME/ralliart-build}"
BR="$WORK/buildroot"
OUT="$WORK/output"
EXT="$HERE/buildroot-external"

if [[ "$HERE" == /mnt/* ]]; then
	echo "Hinweis: Das Projekt liegt auf einem Windows-Laufwerk ($HERE)."
	echo "         Gebaut wird in $WORK (Linux-Dateisystem) – das ist deutlich schneller."
fi

need_buildroot() {
	if [ ! -d "$BR" ]; then
		mkdir -p "$WORK"
		git clone --depth 1 --branch "$BR_BRANCH" https://gitlab.com/buildroot.org/buildroot.git "$BR"
	fi
}

do_config() {
	need_buildroot
	make -C "$BR" O="$OUT" BR2_EXTERNAL="$EXT" raspberrypi4_64_defconfig
	"$BR/support/kconfig/merge_config.sh" -m -O "$OUT" "$OUT/.config" "$EXT/configs/ralliart_rpi4.fragment"
	# Optionales Passwort-Override fuer root (z. B. RHU_PASSWORD='...' ./build.sh config).
	# Hinweis: Fuer den SSH-Benutzer "ralliart" zusaetzlich board/rpi4/users.txt anpassen.
	if [ -n "${RHU_PASSWORD:-}" ]; then
		"$BR/utils/config" --file "$OUT/.config" --set-str BR2_TARGET_GENERIC_ROOT_PASSWD "$RHU_PASSWORD"
	fi
	make -C "$BR" O="$OUT" olddefconfig
	# Pruefen, ob alle Fragment-Optionen uebernommen wurden (Tippfehler/fehlende Abhaengigkeiten)
	missing=0
	while IFS= read -r line; do
		[[ "$line" =~ ^BR2_[A-Z0-9_]+= ]] || continue
		if [ -n "${RHU_PASSWORD:-}" ] && [[ "$line" == BR2_TARGET_GENERIC_ROOT_PASSWD=* ]]; then
			continue
		fi
		grep -qxF "$line" "$OUT/.config" || { echo "  nicht uebernommen: $line"; missing=1; }
	done < "$EXT/configs/ralliart_rpi4.fragment"
	if [ "$missing" -ne 0 ]; then
		echo "Fehler: Nicht alle Optionen aus ralliart_rpi4.fragment wurden uebernommen (siehe oben; make menuconfig pruefen)." >&2
		exit 1
	fi
	echo "Konfiguration vollstaendig."
}

do_push() {
	# Laptop per LAN-Kabel am Pi; sudo fragt nach dem Passwort von "ralliart"
	local host="ralliart@${1:-ralliart.local}"
	local key="${SSH_KEY:-$HOME/.ssh/ralliart_ed25519}"
	local tarball q_tarball
	tarball="$(mktemp /tmp/rhu-push.XXXXXX.tar)"
	printf -v q_tarball '%q' "$tarball"
	trap "rm -f -- $q_tarball" EXIT

	# "all" kopiert auch geänderte Startskripte (rootfs-overlay) nach target/
	make -C "$OUT" ralliart-hu-rebuild all
	# App + Dateien, die sich ohne Flashen tauschen lassen (Daten unter /data bleiben)
	local files=(
		usr/bin/ralliart-hu
		usr/bin/ralliart-splash
		usr/lib/gstreamer-1.0/libgstvideo4linux2.so
		usr/libexec/ralliart/session
		usr/libexec/ralliart/obexd-loop
		etc/init.d/S00splash
		etc/init.d/S07udev
		etc/init.d/S08ralliart
		etc/init.d/S22watchdog
		etc/init.d/S31audio
		etc/init.d/S42btaudio
		etc/init.d/S43obex
	)
	# Besitzer root – sonst gehörten die Dateien auf dem Pi dem Benutzer "ralliart" (uid 1000)
	tar -C "$OUT/target" --owner=0 --group=0 --numeric-owner -cf "$tarball" "${files[@]}"
	# -O: klassisches SCP-Protokoll – dropbear auf dem Pi hat keinen sftp-server
	scp -O -i "$key" "$tarball" "$host":/tmp/rhu-push.tar
	# GStreamer-Plugin-Liste löschen (wird mit neuen Plugins neu aufgebaut).
	# trap garantiert, dass / selbst bei einem Fehler wieder read-only gemountet wird.
	ssh -t -i "$key" "$host" "sudo sh -c '
		set -e
		rw=0
		cleanup() {
			rm -f /tmp/rhu-push.tar
			if [ \"\$rw\" -eq 1 ]; then
				sync
				mount -o remount,ro / || true
			fi
		}
		trap cleanup EXIT
		mount -o remount,rw /
		rw=1
		/etc/init.d/S08ralliart stop || /etc/init.d/S32ralliart stop || true
		/etc/init.d/S43obex stop || true
		/etc/init.d/S42btaudio stop || true
		tar -xf /tmp/rhu-push.tar -C /
		rm -f /tmp/rhu-push.tar /data/ralliart/gst-registry.bin
		sync
		mount -o remount,ro /
		rw=0
		/etc/init.d/S31audio apply
		/etc/init.d/S42btaudio start
		/etc/init.d/S43obex start
		/etc/init.d/S08ralliart start
	'"
}

case "${1:-all}" in
config)
	do_config
	;;
all)
	[ -f "$OUT/.config" ] || do_config
	make -C "$OUT" -j"$(nproc)"
	bash "$HERE/tools/check-qml.sh" "$OUT"
	echo "Image: $OUT/images/sdcard.img"
	;;
app)
	make -C "$OUT" ralliart-hu-rebuild all -j"$(nproc)"
	bash "$HERE/tools/check-qml.sh" "$OUT"
	;;
menuconfig)
	make -C "$OUT" menuconfig
	;;
push)
	do_push "${2:-}"
	;;
*)
	sed -n '2,10p' "$0"
	exit 1
	;;
esac
