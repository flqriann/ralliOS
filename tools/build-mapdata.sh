#!/usr/bin/env bash
# Offline-Kartendaten für RalliOS erzeugen (in WSL ausführen):
#
#   wsl -d Ubuntu-24.04 -- bash /mnt/c/.../RalliOS/tools/build-mapdata.sh [at|wn350|alpen]
#
#   at     nur Österreich (schnell, zum Testen, ca. 1,8 GB)
#   wn350  Kreis 350 km um Wiener Neustadt + einfache Weltkarte (ca. 6–7 GB)
#   alpen  Österreich + alle Nachbarländer (ca. 20 GB)
#
# Regionen mit Kreis (CENTER/RADIUS_KM): Daten werden exakt auf den Kreis
# zugeschnitten; dazu kommt world.mbtiles (nur Wasser/Land/Grenzen, Zoom 0–5,
# ohne Namen) als Hintergrund für den Rest der Welt.
#
# Ergebnis: ~/ralliart-maps/<region>/out/
#   tiles.mbtiles        Vektorkarte (OpenMapTiles-Schema, Planetiler)
#   style.json, fonts/   Kartenstil + Schriften
#   valhalla_tiles.tar   Routing-Graph (Valhalla, gleiche Version wie im Image)
#   valhalla.json        Routing-Konfiguration für den Pi (/data/maps)
#   places.db            Zielsuche
# Aufspielen: tools/upload-maps.sh
#
# Jeder Schritt legt eine Marke an; ein abgebrochener Lauf setzt dort fort.
set -euo pipefail
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin

REGION="${1:-alpen}"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
WORK="$HOME/ralliart-maps/$REGION"
OUT="$WORK/out"
TOOLS="$HOME/ralliart-maps/tools"
DEVICE_MAPS=/data/maps
JOBS=$(nproc)

# Geofabrik-Pfade (ohne -latest.osm.pbf). Teilgebiete (Bayern, Italien Nordost,
# polnische Woiwodschaften) statt ganzer Länder, wo der Kreis nur den Rand streift.
CENTER=""; RADIUS_KM=""
case "$REGION" in
	at)    EXTRACTS="europe/austria" ;;
	alpen) EXTRACTS="europe/austria europe/germany europe/switzerland europe/liechtenstein europe/italy
	              europe/slovenia europe/hungary europe/slovakia europe/czech-republic" ;;
	wn350) EXTRACTS="europe/austria europe/czech-republic europe/slovakia europe/hungary europe/slovenia
	              europe/croatia europe/bosnia-herzegovina europe/serbia europe/germany/bayern
	              europe/italy/nord-est europe/poland/slaskie europe/poland/opolskie
	              europe/poland/malopolskie europe/poland/dolnoslaskie"
	       CENTER="47.8136 16.2434"; RADIUS_KM=350 ;;   # Wiener Neustadt
	*) echo "Unbekannte Region: $REGION (at | wn350 | alpen)"; exit 1 ;;
esac
COUNTRIES=$(for e in $EXTRACTS; do basename "$e"; done | tr '\n' ' ')

VALHALLA_VERSION=$(sed -n 's/^VALHALLA_VERSION = //p' "$ROOT/buildroot-external/package/valhalla/valhalla.mk")
[ -n "$VALHALLA_VERSION" ] || { echo "VALHALLA_VERSION konnte nicht aus valhalla.mk gelesen werden"; exit 1; }
FONTS_URL=https://github.com/openmaptiles/fonts/releases/download/v2.0/v2.0.zip

step() { echo; echo "==> $*"; }
done_mark() { touch "$WORK/.done-$1"; }
is_done() { [ -f "$WORK/.done-$1" ]; }

# ---- Werkzeuge prüfen --------------------------------------------------------------
PKGS="osmium-tool openjdk-21-jre-headless python3-pyosmium unzip curl cmake pkg-config g++ make \
protobuf-compiler libprotobuf-dev libboost-dev libsqlite3-dev libspatialite-dev libsqlite3-mod-spatialite spatialite-bin \
libgeos-dev libluajit-5.1-dev liblz4-dev zlib1g-dev libcurl4-openssl-dev libssl-dev libexpat1-dev"
missing=""
for p in $PKGS; do dpkg -s "$p" >/dev/null 2>&1 || missing="$missing $p"; done
if [ -n "$missing" ]; then
	echo "Es fehlen Pakete. Bitte einmal in WSL ausführen (fragt nach deinem Linux-Passwort):"
	echo
	echo "  sudo apt-get update && sudo apt-get install -y$missing"
	echo
	exit 2
fi

mkdir -p "$WORK/pbf" "$OUT" "$TOOLS"
free_gb=$(df -BG --output=avail "$HOME" | tail -1 | tr -dc 0-9)
echo "Region: $REGION ($COUNTRIES) · Valhalla $VALHALLA_VERSION · frei: ${free_gb} GB"

# ---- 1. OSM-Daten -------------------------------------------------------------------
if ! is_done download; then
	step "OSM-Daten von Geofabrik laden"
	for e in $EXTRACTS; do
		f="$WORK/pbf/$(basename "$e").osm.pbf"
		[ -s "$f" ] && continue
		curl -fL --retry 5 -C - -o "$f.part" "https://download.geofabrik.de/$e-latest.osm.pbf"
		mv "$f.part" "$f"
	done
	done_mark download
fi

if ! is_done merge; then
	step "Länder zusammenführen"
	pbfs=()
	for e in $EXTRACTS; do
		pbfs+=("$WORK/pbf/$(basename "$e").osm.pbf")
	done
	set -- "${pbfs[@]}"
	if [ -n "$CENTER" ]; then
		# zusammenführen und exakt auf den Kreis zuschneiden
		osmium merge --overwrite -o "$WORK/merged.osm.pbf" "$@"
		# shellcheck disable=SC2086
		python3 "$HERE/mapdata/circle.py" $CENTER "$RADIUS_KM" "$WORK/circle.geojson" > "$WORK/circle.bbox"
		osmium extract --overwrite -s smart --set-bounds -p "$WORK/circle.geojson" \
			-o "$WORK/region.osm.pbf" "$WORK/merged.osm.pbf"
		rm -f "$WORK/merged.osm.pbf"
	elif [ $# -eq 1 ]; then
		ln -sf "$1" "$WORK/region.osm.pbf"
	else
		osmium merge --overwrite -o "$WORK/region.osm.pbf" "$@"
	fi
	done_mark merge
fi

# ---- 2. Valhalla (Host-Werkzeuge in derselben Version wie im Image) ------------------
VH="$TOOLS/valhalla-$VALHALLA_VERSION"
if [ ! -x "$VH/build/valhalla_build_tiles" ]; then
	step "Valhalla $VALHALLA_VERSION für den PC bauen (einmalig, ~15 min)"
	[ -d "$VH" ] || git clone --depth 1 --branch "$VALHALLA_VERSION" --recurse-submodules --shallow-submodules \
		https://github.com/valhalla/valhalla.git "$VH"
	cmake -S "$VH" -B "$VH/build" -DCMAKE_BUILD_TYPE=Release \
		-DENABLE_SERVICES=OFF -DENABLE_HTTP=OFF -DENABLE_PYTHON_BINDINGS=OFF -DENABLE_TESTS=OFF \
		-DENABLE_GEOTIFF=OFF -DENABLE_CCACHE=OFF -DENABLE_SINGLE_FILES_WERROR=OFF
	cmake --build "$VH/build" -j "$JOBS" --target valhalla_build_tiles \
		valhalla_build_admins valhalla_build_extract
fi
VB="$VH/build"
# valhalla_build_config ist ein Python-Skript
VCONFIG="$VB/valhalla_build_config"
[ -x "$VCONFIG" ] || VCONFIG="$VH/scripts/valhalla_build_config"

if ! is_done valhalla; then
	step "Routing-Graph bauen"
	rm -rf "$WORK/valhalla_tiles"
	python3 "$VCONFIG" \
		--mjolnir-tile-dir "$WORK/valhalla_tiles" \
		--mjolnir-tile-extract "$OUT/valhalla_tiles.tar" \
		--mjolnir-admin "$WORK/admins.sqlite" \
		--mjolnir-concurrency "$JOBS" > "$WORK/valhalla-build.json"
	"$VB/valhalla_build_admins" -c "$WORK/valhalla-build.json" "$WORK/region.osm.pbf"
	"$VB/valhalla_build_tiles" -c "$WORK/valhalla-build.json" "$WORK/region.osm.pbf"
	"$VB/valhalla_build_extract" -c "$WORK/valhalla-build.json" -v --overwrite
	rm -rf "$WORK/valhalla_tiles"
	[ -f "$WORK/admins.sqlite" ] && cp "$WORK/admins.sqlite" "$OUT/admins.sqlite"
	# Konfiguration für den Pi: nur das Archiv, Pfade unter /data/maps
	python3 "$VCONFIG" \
		--mjolnir-tile-dir "$DEVICE_MAPS/valhalla_tiles" \
		--mjolnir-tile-extract "$DEVICE_MAPS/valhalla_tiles.tar" \
		--mjolnir-admin "$DEVICE_MAPS/admins.sqlite" \
		--mjolnir-max-cache-size 134217728 \
		--mjolnir-concurrency 1 > "$OUT/valhalla.json"
	done_mark valhalla
fi

# ---- 3. Vektorkarte -------------------------------------------------------------------
PT="$TOOLS/planetiler.jar"
if [ ! -s "$PT" ]; then
	step "Planetiler laden"
	curl -fL -o "$PT.part" "https://github.com/onthegomap/planetiler/releases/latest/download/planetiler.jar"
	mv "$PT.part" "$PT"
fi
# Zusatzquellen selbst laden (Planetilers eigener Download bricht ab, sobald
# ein Server nicht antwortet)
PD="$TOOLS/planetiler-data"
NE="$PD/natural_earth_vector.sqlite.zip"
LC="$PD/lake_centerline.shp.zip"
WP="$PD/water-polygons-split-3857.zip"
fetch() {   # fetch <ziel> <url>
	[ -s "$1" ] && return 0
	curl -fL --retry 3 --connect-timeout 20 -o "$1.part" "$2" && mv "$1.part" "$1"
}
if ! is_done tiles; then
	step "Zusatzdaten für die Karte laden"
	mkdir -p "$PD"
	fetch "$NE" https://naciscdn.org/naturalearth/packages/natural_earth_vector.sqlite.zip
	fetch "$LC" https://github.com/acalcutt/osm-lakelines/releases/download/v12/lake_centerline.shp.zip
	if [ -f "$PD/.water-placeholder" ]; then
		# Ersatz vom letzten Mal: echte Meeresflächen erneut versuchen
		if rm -f "$WP" && fetch "$WP" https://osmdata.openstreetmap.de/download/water-polygons-split-3857.zip; then
			rm -f "$PD/.water-placeholder"
		fi
	fi
	if ! fetch "$WP" https://osmdata.openstreetmap.de/download/water-polygons-split-3857.zip; then
		echo
		echo "!! osmdata.openstreetmap.de ist nicht erreichbar – Meeresflächen werden ausgelassen."
		echo "   Für Österreich ohne Folgen. Bei 'alpen' fehlen nur die Meere an den Küsten;"
		echo "   später nachholen mit: rm $WORK/.done-tiles und das Skript erneut starten."
		python3 "$HERE/mapdata/empty-water.py" "$WP"
		touch "$PD/.water-placeholder"
	fi

	step "Kartenkacheln erzeugen"
	# WSL legt alles in einer virtuellen Platte auf C: ab – läuft C: voll,
	# bricht der Bau mitten drin ab. Vorher prüfen.
	if [ -d /mnt/c ]; then
		host_free=$(df -BG --output=avail /mnt/c | tail -1 | tr -dc 0-9)
		if [ "${host_free:-0}" -lt 40 ]; then
			echo "!! Auf C: sind nur ${host_free} GB frei – für die Kartenkacheln braucht es ca. 40 GB."
			echo "   Platz schaffen (z. B. WSL-Platte mit diskpart verkleinern) und erneut starten."
			exit 3
		fi
	fi
	mem=$(( $(free -m | awk '/Mem:/{print $2}') * 2 / 3 / 1024 ))
	[ "$mem" -lt 2 ] && mem=2
	# --nodemap-type=sparsearray: Zwischenspeicher wächst mit der Region (wenige GB).
	# "array" legt immer ~76 GB an (nach der höchsten Knotennummer weltweit).
	bounds=()
	[ -s "$WORK/circle.bbox" ] && bounds=(--bounds="$(cat "$WORK/circle.bbox")")
	java -Xmx${mem}g -jar "$PT" \
		--osm-path="$WORK/region.osm.pbf" "${bounds[@]}" \
		--natural_earth_path="$NE" --lake_centerlines_path="$LC" --water_polygons_path="$WP" \
		--output="$OUT/tiles.mbtiles" --force \
		--maxzoom=14 --languages=de,en \
		--storage=mmap --nodemap-type=sparsearray \
		--tmpdir="$WORK/planetiler-tmp"
	rm -rf "$WORK/planetiler-tmp"
	if [ -n "$CENTER" ]; then
		step "Weltkarte (nur Wasser, Land, Grenzen – ohne Namen)"
		java -Xmx${mem}g -jar "$PT" \
			--osm-path="$WORK/region.osm.pbf" --bounds=world \
			--natural_earth_path="$NE" --lake_centerlines_path="$LC" --water_polygons_path="$WP" \
			--only_layers=water,landcover,boundary \
			--output="$OUT/world.mbtiles" --force \
			--maxzoom=5 --languages=de \
			--storage=mmap --nodemap-type=sparsearray \
			--tmpdir="$WORK/planetiler-tmp"
		rm -rf "$WORK/planetiler-tmp"
	fi
	done_mark tiles
fi

# ---- 4. Stil + Schriften ----------------------------------------------------------------
if ! is_done style; then
	step "Kartenstil und Schriften"
	sed "s|@MAPS@|$DEVICE_MAPS|g" "$HERE/mapdata/style.json" > "$OUT/style.json"
	[ -s "$OUT/world.mbtiles" ] && python3 "$HERE/mapdata/add-world.py" "$OUT/style.json" "$DEVICE_MAPS"
	if [ ! -s "$TOOLS/fonts.zip" ]; then
		curl -fL -o "$TOOLS/fonts.zip.part" "$FONTS_URL"
		mv "$TOOLS/fonts.zip.part" "$TOOLS/fonts.zip"
	fi
	rm -rf "$OUT/fonts" "$WORK/fonts-tmp"
	mkdir -p "$OUT/fonts" "$WORK/fonts-tmp"
	unzip -q "$TOOLS/fonts.zip" -d "$WORK/fonts-tmp"
	for f in "Noto Sans Regular" "Noto Sans Bold"; do
		src=$(find "$WORK/fonts-tmp" -type d -name "$f" | head -1)
		[ -n "$src" ] || { echo "Schrift fehlt im Archiv: $f"; exit 1; }
		cp -r "$src" "$OUT/fonts/"
	done
	rm -rf "$WORK/fonts-tmp"
	done_mark style
fi

# ---- 5. Zielsuche ---------------------------------------------------------------------------
if ! is_done places; then
	step "Suchindex erzeugen"
	python3 "$HERE/mapdata/build-places.py" "$WORK/region.osm.pbf" "$OUT/places.db" "$WORK/places-tmp"
	rm -rf "$WORK/places-tmp"
	done_mark places
fi

step "Fertig"
du -sh "$OUT"/* | sed "s|$OUT/||"
echo
echo "Aufspielen (Pi per LAN verbunden):"
echo "  wsl -d Ubuntu-24.04 -- bash $ROOT/tools/upload-maps.sh $REGION"
