#!/usr/bin/env bash
# Prüft die QML-Dateien gegen die Qt-Version im Image (z. B. 6.8) statt gegen
# das Desktop-Qt. Findet Typen, die es auf dem Pi noch nicht gibt (wie "Shear").
# Aufruf durch build.sh nach dem Bau der App.
set -euo pipefail
OUT="${1:?Buildroot-Ausgabeverzeichnis}"
LINT="$OUT/host/bin/qmllint"
QMLDIR="$OUT/host/aarch64-buildroot-linux-gnu/sysroot/usr/lib/qt6/qml"
APPDIR=$(ls -d "$OUT"/build/ralliart-hu-* 2>/dev/null | head -n1 || true)
[ -x "$LINT" ] && [ -n "$APPDIR" ] || { echo "check-qml: übersprungen (qmllint/App-Build fehlt)"; exit 0; }

problems=$(cd "$APPDIR" && "$LINT" -I "$QMLDIR" -I "$APPDIR" "$APPDIR"/Ralliart/qml/*.qml 2>&1 \
	| grep -E "was not found\. Did you add all imports|\[missing-property\]" \
	| grep -v "QQuickItem was not found" \
	| grep -v -E 'Could not find property "(fill|visible)"' || true)   # C++-Elemente: Basis QQuickItem unaufgelöst
if [ -n "$problems" ]; then
	echo
	echo "!!! QML nutzt Typen, die es im Qt des Images nicht gibt – die Oberfläche würde nicht starten:"
	echo "$problems" | sed "s|$APPDIR/Ralliart/||"
	exit 1
fi
echo "check-qml: QML passt zur Qt-Version des Images."
