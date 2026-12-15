#!/bin/bash
# Testy na mutacje: kazda zmiana ponizej ma wywalic test_v31 - inaczej test nic nie pilnuje.
# Uzycie: testy/mutacje.sh   (z folderu firmware/aplikacja; nic nie zmienia w zrodlach, pracuje na kopii w /tmp)
cd "$(dirname "$0")/.." || exit 1
M=/tmp/spd70_mutacje; rm -rf $M; mkdir -p $M
zle=0
mut() {   # opis plik wzor zamiennik
    cp -r . $M/k 2>/dev/null; sed -i "s|$3|$4|" "$M/k/$2"
    if cmp -s "$2" "$M/k/$2"; then echo "MUTACJA NIE ZADZIALALA (wzor nie znaleziony): $1"; zle=1; rm -rf $M/k; return; fi
    gcc -w -o $M/t $M/k/testy/test_v31.c $M/k/wlasny.c $M/k/obroty.c -lm 2>/dev/null && $M/t >/dev/null 2>&1
    w=$?
    if [ $w -eq 0 ]; then   # test_v31 przepuscil - drugie sito: symulacja kola 5-60 km/h
        gcc -w -I $M/k -o $M/s ../../narzedzia/sim_dyn.c $M/k/obroty.c $M/k/wlasny.c -lm 2>/dev/null && $M/s -t >/dev/null 2>&1; w=$?
    fi
    if [ $w -eq 0 ]; then echo "MUTACJA PRZEZYLA: $1"; zle=1; else echo "zabita: $1"; fi
    rm -rf $M/k
}
mut "ODR odwrocony"                      obroty.c 'if (b <= ODR_GORA) o->odr = 1; else if (b >= ODR_DOL) o->odr = 0;' 'if (b <= ODR_GORA) o->odr = 0; else if (b >= ODR_DOL) o->odr = 1;'
mut "t_gest odwrocony"                   obroty.c '(int32_t)(o->t_gest - t) > 0' '(int32_t)(o->t_gest - t) < 0'
mut "OBR_ODSTEP_MAX 8 odczytow/s"        obroty.h 'define OBR_ODSTEP_MAX (OBR_HZ / 16)' 'define OBR_ODSTEP_MAX (OBR_HZ / 8)'
mut "OBR_ODSTEP_MAX 32 odczyty/s"        obroty.h 'define OBR_ODSTEP_MAX (OBR_HZ / 16)' 'define OBR_ODSTEP_MAX (OBR_HZ / 32)'
mut "postoj: odwrocone 10 s"             obroty.c 't - o->t_stop < OBR_POSTOJ_GESTO' 't - o->t_stop > OBR_POSTOJ_GESTO'
mut "postoj: 8/s na stale"               obroty.h 'define OBR_ODSTEP_POSTOJ (OBR_HZ / 2)' 'define OBR_ODSTEP_POSTOJ (OBR_HZ / 8)'
mut "postoj: ruch nie wlacza 64/s"       obroty.c 'if (obroty_szybko(o)) return OBR_ODSTEP_RUSZ;' 'if (0) return OBR_ODSTEP_RUSZ;'
mut "postoj: t_stop porownanie wprost"   obroty.c 't - o->t_stop < OBR_POSTOJ_GESTO' 'o->t_stop + OBR_POSTOJ_GESTO > t'
mut "WL_ILE = 0"                         wlasny.h 'define WL_ILE (6 \* OBR_T32)' 'define WL_ILE 0'
mut "WL_ILE 2x za dlugie"                wlasny.h 'define WL_ILE (6 \* OBR_T32)' 'define WL_ILE (30 * OBR_T32)'
mut "WL_CO za krotkie"                   wlasny.h 'define WL_CO (OBR_HZ / 4)' 'define WL_CO (OBR_HZ / 8)'
mut "WL_CO za dlugie"                    wlasny.h 'define WL_CO (OBR_HZ / 4)' 'define WL_CO (OBR_HZ / 2)'
mut "WL_ZYCIE"                           wlasny.h 'define WL_ZYCIE (2 \* OBR_HZ)' 'define WL_ZYCIE (4 * OBR_HZ)'
mut "mniejsza predkosc zamiast wiekszej" obroty.c 'if (av > aw) aw = av;' 'if (av < aw) aw = av;'
mut "tylko w (bez wv)"                   obroty.c 'if (av > aw) aw = av;' ''
mut "bez zaokraglenia powrotu okresu"    wlasny.c 'd = d >= 0 ? (d + WL_WRACA - 1) / WL_WRACA : -((-d + WL_WRACA - 1) / WL_WRACA);' 'd = d / WL_WRACA;'
mut "wzmocnienie kola wirtualnego bez odstepu" obroty.c 'e \* GL_K2 \* kd / 1024' 'e * GL_K2 * 8 / 1024'
mut "NA_OBROT 6"                         obroty.h 'define OBR_NA_OBROT 8 ' 'define OBR_NA_OBROT 6 '
mut "stopien +3 zamiast +4"              obroty.h 'define OBR_NA_STOPIEN 4' 'define OBR_NA_STOPIEN 3'
mut "najwyzszy stopien 20"               obroty.h 'define OBR_STOPIEN_MAX 4' 'define OBR_STOPIEN_MAX 3'
mut "wolno: obrot poza oknem"            obroty.c 'b = okr / OBR_NA_OBROT_NAJW;' 'b = naj;'
mut "ulamek odstepu przepada"            obroty.c 'return (o->ul + odstep_ruch(o, stopien_teraz(o, t))) >> 8;' 'return odstep_ruch(o, stopien_teraz(o, t)) >> 8;'
mut "stopien nie spada"                  obroty.c 'while (o->stopien \&\& d < prog' 'while (0 \&\& d < prog'
mut "drgania nie podnosza stopnia"       obroty.c 'd >= prog\[o->stopien\]) o->stopien++' '0) o->stopien++'
rm -rf $M
exit $zle
