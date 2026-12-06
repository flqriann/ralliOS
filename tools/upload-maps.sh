#!/usr/bin/env bash
# Kartendaten per LAN auf den Pi kopieren (fortsetzbar, nur Änderungen):
#
#   wsl -d Ubuntu-24.04 -- bash /mnt/c/.../RalliOS/tools/upload-maps.sh [alpen|wn350|at] [host]
#
# Voraussetzung: SSH-Schlüssel für den Benutzer "ralliart" (wie beim normalen SSH-Zugang).
set -euo pipefail
REGION="${1:-alpen}"
HOST="${2:-192.168.0.52}"
OUT="$HOME/ralliart-maps/$REGION/out"

[ -f "$OUT/valhalla_tiles.tar" ] || { echo "Keine Daten in $OUT – erst tools/build-mapdata.sh $REGION"; exit 1; }

# Schlüssel des Pi-Zugangs (liegt unter Windows); WSL verlangt Rechte 600,
# daher einmal nach ~/.ssh kopieren
KEY="$HOME/.ssh/ralliart_ed25519"
if [ ! -f "$KEY" ]; then
	WINKEY=$(ls /mnt/c/Users/*/.ssh/ralliart_ed25519 2>/dev/null | head -1 || true)
	[ -n "$WINKEY" ] || { echo "Schlüssel ralliart_ed25519 nicht gefunden"; exit 1; }
	mkdir -p "$HOME/.ssh" && chmod 700 "$HOME/.ssh"
	cp "$WINKEY" "$KEY" && chmod 600 "$KEY"
fi
SSH_ARGS=(-i "$KEY" -o IdentitiesOnly=yes)
SSH="ssh -i '$KEY' -o IdentitiesOnly=yes"

echo "Freier Platz auf dem Pi:"
ssh "${SSH_ARGS[@]}" "ralliart@$HOST" df -h /data | tail -1
need=$(du -sm "$OUT" | cut -f1)
echo "Zu übertragen: ${need} MB"

# --delay-updates: geänderte Dateien werden erst am Ende ausgetauscht, die App
# sieht also nie halbe Dateien. Abgebrochene Übertragungen setzen fort.
rsync -a -e "$SSH" --partial-dir=.rsync-partial --delay-updates --delete --info=progress2 \
	"$OUT/" "ralliart@$HOST:/data/maps/"
echo "Fertig. Die neuen Karten gelten nach dem nächsten Start der Anzeige."
