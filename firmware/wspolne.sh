# Ustawienia wspolne dla skryptow budowania. SD=s312 (domyslnie) albo SD=s112.
SD=${SD:-s312}
case $SD in
    s312) SUF=;      REQ=0xBB ;;
    s112) SUF=_s112; REQ=0xB8 ;;
    *) echo "SD musi byc s312 albo s112"; exit 1 ;;
esac
NRFUTIL=${NRFUTIL:-nrfutil}
GCC_FOLDER=${GCC_FOLDER:-$(dirname "$(command -v arm-none-eabi-gcc)")/}
MAKE_ARG=(SD=$SD GNU_INSTALL_ROOT="$GCC_FOLDER" GNU_VERSION="$(arm-none-eabi-gcc -dumpversion)" GNU_PREFIX=arm-none-eabi)
zbuduj() {   # folder z Makefile, plik wynikowy
    rm -f "$1/_build$SUF/$2"
    (cd "$1" && LC_ALL=C make -j"$(nproc)" "${MAKE_ARG[@]}") > /tmp/spd70_make.txt 2>&1 || { grep -E "error|Error|Brak|undefined|No such|No rule" /tmp/spd70_make.txt | head; echo "BUDOWANIE NIEUDANE - caly zapis: /tmp/spd70_make.txt"; exit 1; }
    test -f "$1/_build$SUF/$2" || { echo "BUDOWANIE NIEUDANE - brak pliku $2"; exit 1; }
}
