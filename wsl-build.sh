#!/usr/bin/env bash
# Startet build.sh in WSL mit sauberem PATH (Windows-Pfade mit Leerzeichen
# bringen Buildroot zum Abbruch) und schreibt ein Log nach ~/ralliart-build/build-<cmd>.log.
#   wsl -d Ubuntu-24.04 -- bash /mnt/c/.../RalliOS/wsl-build.sh [config|all|app|push [host]]
export PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
cd "$(dirname "$0")"
mkdir -p "$HOME/ralliart-build"
if [ $# -eq 0 ]; then
	set -- all
fi
bash ./build.sh "$@" 2>&1 | tee "$HOME/ralliart-build/build-$1.log"
exit "${PIPESTATUS[0]}"
