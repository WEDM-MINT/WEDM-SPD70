// Testy rozpoznawania polecen (PC).
#include <stdio.h>
#include "../polecenia.h"
static int bledy = 0;
static void t(const char * s, pol_rodzaj_t r, unsigned a1, int a2)
{
    polecenie_t p; polecenie_rozpoznaj(s, &p);
    if (p.rodzaj != r || (r == POL_POD && (p.arg1 != a1 || p.arg2 != a2)))
    { printf("BLAD '%s' -> %d %u %d\n", s, p.rodzaj, p.arg1, p.arg2); bledy++; }
}
int main(void)
{
    t("info", POL_INFO,0,0); t("INFO\r\n", POL_INFO,0,0); t(" dfu ", POL_DFU,0,0);
    t("reset", POL_RESET,0,0); t("piny", POL_NIEZNANE,0,0); t("obr\n", POL_NIEZNANE,0,0); t("i2c", POL_NIEZNANE,0,0); t("pomoc", POL_POMOC,0,0); t("acc\r\n", POL_NIEZNANE,0,0); t("Pomoc", POL_POMOC,0,0);
    t("pin 17 1", POL_NIEZNANE,0,0);
    t("pod 2 1999", POL_POD,2,1999); t("pod 0", POL_POD,0,0); t("pod 3\r\n", POL_POD,3,0); t("pod 2 1500", POL_POD,2,1500); t("POD 1", POL_POD,1,0);
    t("pod 4", POL_NIEZNANE,0,0); t("pod", POL_NIEZNANE,0,0); t("pod 2 x", POL_NIEZNANE,0,0); t("pod 2 99999", POL_NIEZNANE,0,0); t("pod 21", POL_NIEZNANE,0,0);
    t("dfux", POL_NIEZNANE,0,0); t("", POL_NIEZNANE,0,0);
    printf(bledy ? "TESTY: %d bledow\n" : "TESTY OK\n", bledy);
    return bledy != 0;
}
