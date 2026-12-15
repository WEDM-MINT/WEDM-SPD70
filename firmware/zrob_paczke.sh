#!/bin/bash
# Paczka do aktualizacji przez Bluetooth (sama aplikacja), podpisana klucze/prywatny.pem.
# Uzycie: [SD=s112] ./zrob_paczke.sh NUMER   -> paczki/spd70w_vNUMER.zip ; wyslanie: ../narzedzia/dfu.py paczka.zip
# NUMER nie moze byc nizszy od numeru programu, ktory jest w czujniku - bootloader takiej paczki nie przyjmie.
# SD musi byc takie samo, jak przy pierwszym wgraniu kablem.
set -e
cd "$(dirname "$0")"; . ./wspolne.sh
W=${1:?podaj numer paczki, np. 33}
zbuduj aplikacja/armgcc spd70w.hex
mkdir -p paczki
$NRFUTIL nrf5sdk-tools pkg generate --hw-version 52 --sd-req $REQ \
  --application aplikacja/armgcc/_build$SUF/spd70w.hex --application-version "$W" \
  --key-file klucze/prywatny.pem "paczki/spd70w_v$W$SUF.zip" | tail -1
ls -l "paczki/spd70w_v$W$SUF.zip"
