#!/bin/bash
# Sklada caly obraz czujnika: pakiet radiowy + bootloader + aplikacja + ustawienia bootloadera -> calosc[_s112].hex
# Niczego nie wgrywa. Uzycie: [SD=s112] ./zloz_calosc.sh [NUMER, domyslnie 33]
set -e
cd "$(dirname "$0")"; . ./wspolne.sh
W=${1:-33}
test -f klucze/dfu_public_key.c || { echo "Najpierw ./nowe_klucze.sh"; exit 1; }
if [ $SD = s112 ]; then
    SDK=$(cd aplikacja/armgcc && make -s "${MAKE_ARG[@]}" pokaz_sdk)
    RADIO="$SDK/components/softdevice/s112/hex/s112_nrf52_6.1.1_softdevice.hex"
else
    RADIO=ANT_s312_nrf52810_6.1.1.hex
fi
test -f "$RADIO" || { echo "Brak pakietu radiowego: $RADIO (opis w README)"; exit 1; }
zbuduj bootloader/armgcc spd70_bootloader.hex
zbuduj aplikacja/armgcc spd70w.hex
$NRFUTIL nrf5sdk-tools settings generate --family NRF52810 --application aplikacja/armgcc/_build$SUF/spd70w.hex \
  --application-version "$W" --bootloader-version 1 --bl-settings-version 2 ustawienia_bl.hex >/dev/null
"${PYTHON:-python3}" - "$RADIO" "bootloader/armgcc/_build$SUF/spd70_bootloader.hex" "aplikacja/armgcc/_build$SUF/spd70w.hex" ustawienia_bl.hex "calosc$SUF.hex" <<'P'
import sys
from intelhex import IntelHex
a = IntelHex(sys.argv[1])
for f in sys.argv[2:-1]:
    a.merge(IntelHex(f), overlap='replace')
a.write_hex_file(sys.argv[-1])
P
ls -l "calosc$SUF.hex"
