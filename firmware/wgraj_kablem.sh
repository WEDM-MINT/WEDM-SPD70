#!/bin/bash
# Pierwsze wgranie kablem (J-Link + OpenOCD). KASUJE CALA PAMIEC CZUJNIKA, razem z fabrycznym programem - bez powrotu.
# Pozniejsze aktualizacje przez Bluetooth: zrob_paczke.sh i ../narzedzia/dfu.py.
# Uzycie: [SD=s112] ./wgraj_kablem.sh [NUMER]
set -e
cd "$(dirname "$0")"; . ./wspolne.sh
./zloz_calosc.sh "${1:-33}"
read -r -p "To na zawsze usunie fabryczny program czujnika. Wpisz TAK, aby wgrac: " odp
[ "$odp" = TAK ] || { echo "Przerwane, nic nie wgrano."; exit 1; }
openocd -c "adapter driver jlink; transport select swd; adapter speed 1000" -f target/nordic/nrf52.cfg \
  -c "init; halt; nrf5 mass_erase; program calosc$SUF.hex verify; reset run; shutdown" 2>&1 | tee /tmp/spd70_openocd.txt | grep -E "Verified|Error" \
  || { tail -15 /tmp/spd70_openocd.txt; exit 1; }
grep -q "Verified OK" /tmp/spd70_openocd.txt || { echo "WGRANIE NIEPOTWIERDZONE - zapis: /tmp/spd70_openocd.txt"; exit 1; }
