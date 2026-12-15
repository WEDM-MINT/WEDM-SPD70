#!/bin/bash
# Wlasna para kluczy do podpisywania aktualizacji. Robi sie raz, przed pierwszym budowaniem.
# klucze/prywatny.pem schowaj i zrob kopie: bez niego nie wgrasz juz nic przez Bluetooth do zamknietego czujnika.
set -e
cd "$(dirname "$0")"; . ./wspolne.sh
[ -e klucze/prywatny.pem ] && { echo "klucze/prywatny.pem juz jest - nie nadpisuje"; exit 1; }
mkdir -p klucze
$NRFUTIL nrf5sdk-tools keys generate klucze/prywatny.pem
$NRFUTIL nrf5sdk-tools keys display --key pk --format code klucze/prywatny.pem --out_file klucze/dfu_public_key.c
chmod 600 klucze/prywatny.pem
ls -l klucze
