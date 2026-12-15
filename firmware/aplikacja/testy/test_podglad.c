// Testy podgladu dla PC (ramki, okna zdarzen, przepelnienie bufora).
// Z argumentem "zrzut" wypisuje ramki szesnastkowo - sprawdza je dekoder Pythona (narzedzia/test_dekoder.py).
#include <stdio.h>
#include <string.h>
#include "../podglad.h"
static int bledy = 0;
#define BLAD(...) do { printf("BLAD: " __VA_ARGS__); printf("\n"); bledy++; } while (0)

static int s12(uint32_t v) { return (v & 0x800) ? (int)v - 4096 : (int)v; }
// rozpakowanie ramki surowej jak na PC
static int rozpakuj(const uint8_t * b, int xyz[3][3], uint8_t t[3], uint8_t fl[3])
{
    int n = b[1] & 3;      // (bity 3-7 bajtu [1]: bity 8-12 tykniecia 1. probki - tu nieuzywane)
    for (int i = 0; i < n; i++)
    {
        t[i] = b[2 + i]; fl[i] = (uint8_t)((b[19] >> (2 * i)) & 3);
        for (int k = 0; k < 3; k++)
        {
            int bit = 12 * (3 * i + k), bajt = 5 + bit / 8, sh = bit % 8;
            uint32_t w = (uint32_t)(b[bajt] | b[bajt + 1] << 8 | b[bajt + 2] << 16) >> sh;
            xyz[i][k] = s12(w & 0xFFF) * 8;
        }
    }
    return n;
}

static obroty_t o;
static podglad_t p;
static int zrzut = 0;

// Wysyla wszystko, co gotowe; zlicza probki surowe i ramki stanu. Sprawdza ciaglosc wartosci (x = 8 * numer).
static int n_sur, n_stan, n_luk, ost_x;
static void oproznij(uint32_t t)
{
    uint8_t b[POD_RAMKA_MAX];
    int n;
    while ((n = podglad_ramka(&p, &o, t, b)) > 0)
    {
        if (n != 20) BLAD("dlugosc %d", n);
        if (zrzut) { for (int i = 0; i < n; i++) printf("%02x", b[i]); printf("\n"); }
        if (b[0] == POD_STAN_R) n_stan++;
        else
        {
            int xyz[3][3]; uint8_t tt[3], fl[3];
            int k = rozpakuj(b, xyz, tt, fl);
            if (b[1] & 4) n_luk++;
            for (int i = 0; i < k; i++) { ost_x = xyz[i][0]; n_sur++; }
        }
        podglad_wyslana(&p);
    }
}

int main(int argc, char ** argv)
{
    zrzut = argc > 1 && !strcmp(argv[1], "zrzut");
    obroty_init(&o);
    podglad_init(&p);
    o.kat = -12345; o.obroty = 777; o.okres_chw = 300; o.cx = -1500; o.cz = 2000; o.stan = OBR_RUCH;

    // 1. tryb 0 - nic
    podglad_probka(&p, 8, 8, 8, 1, 0);
    { uint8_t b[20]; if (podglad_ramka(&p, &o, 1, b)) BLAD("tryb 0 nadaje"); }

    // 2. tryb 3 (ciagle): wartosci skrajne i ujemne, czasy, flagi
    podglad_tryb(&p, POD_CIAGLE, 0);
    int wz[5][3] = { {8, -8, 16376}, {-16384, 0, 1000}, {2000, -2000, 8}, {0, 0, 0}, {-8, 8, -16384} };
    for (int i = 0; i < 5; i++) podglad_probka(&p, wz[i][0], wz[i][1], wz[i][2], 250u + (uint32_t)i, i == 2 ? OBR_ZM_OBROT : 0);
    uint8_t b[20];
    if (podglad_ramka(&p, &o, 255, b) != 20 || b[0] != POD_STAN_R) BLAD("najpierw stan");
    else
    {
        if (zrzut) { for (int i = 0; i < 20; i++) printf("%02x", b[i]); printf("\n"); }
        podglad_wyslana(&p);
        if ((b[1] & 1) != 1 || (int32_t)(b[6] | b[7] << 8 | b[8] << 16 | (uint32_t)b[9] << 24) != -12345) BLAD("stan kat/ruch");
        if ((int16_t)(b[16] | b[17] << 8) != -1500 || (int16_t)(b[18] | b[19] << 8) != 2000) BLAD("stan srodek");
        if (!(b[1] & 0x20)) BLAD("stan - brak bitu obrotu");
    }
    int widz = 0;
    // 1. ramka od razu (3 probki), reszta (2) czeka, az najstarsza ma 1/4 s
    uint32_t chwile[3] = { 255, 255, 253 + POD_STAN_CO };
    for (int r = 0; r < 3; r++)
    {
        int n;
        while ((n = podglad_ramka(&p, &o, chwile[r], b)) && b[0] == POD_STAN_R) podglad_wyslana(&p);
        if (r == 1) { if (n) BLAD("niepelna ramka za wczesnie"); continue; }
        if (!n) { BLAD("brak ramki %d", r); break; }
        if (zrzut) { for (int i = 0; i < 20; i++) printf("%02x", b[i]); printf("\n"); }
        int xyz[3][3]; uint8_t tt[3], fl[3];
        int k = rozpakuj(b, xyz, tt, fl);
        for (int i = 0; i < k; i++, widz++)
        {
            for (int a = 0; a < 3; a++) if (xyz[i][a] != wz[widz][a]) BLAD("probka %d os %d: %d zamiast %d", widz, a, xyz[i][a], wz[widz][a]);
            if (tt[i] != (uint8_t)(250 + widz)) BLAD("czas probki %d", widz);
            if (((fl[i] & 2) != 0) != (widz == 2)) BLAD("flaga probki %d", widz);
        }
        podglad_wyslana(&p);
    }
    if (widz != 5) BLAD("tryb 3: wyslano %d probek z 5", widz);

    // 3. tryb 3 bez wysylania 200 probek: luka, wysylane ostatnie POD_RING
    podglad_tryb(&p, POD_CIAGLE, 0);
    n_sur = n_stan = n_luk = 0;
    for (uint32_t t = 0; t < 200; t++) podglad_probka(&p, (int)(8 * t), 0, 1000, 1000 + t, 0);
    oproznij(1300);
    if (n_sur != POD_RING || n_luk != 1 || ost_x != 8 * 199) BLAD("przepelnienie: %d probek, luk %d, ost %d", n_sur, n_luk, ost_x);

    // 4. tryb 2: rowna jazda - tylko stan; wstrzas -> 1 s przed + 1 s po
    podglad_tryb(&p, POD_ZDARZ, 0);
    n_sur = n_stan = n_luk = 0;
    uint32_t t = 2000;
    for (int i = 0; i < 200; i++, t += OBR_T32) { podglad_probka(&p, 1000 + (i % 4) * 100, 0, 0, t, i % 7 == 0 ? OBR_ZM_OBROT : 0); oproznij(t); }
    if (n_sur) BLAD("tryb 2 bez zdarzen wyslal %d probek", n_sur);
    if (n_stan < 200 * OBR_T32 / POD_STAN_CO) BLAD("tryb 2: za malo ramek stanu %d", n_stan);
    podglad_probka(&p, 6000, 0, 0, t, 0); oproznij(t); t += OBR_T32;   // wstrzas
    for (int i = 0; i < 100; i++, t += OBR_T32) { podglad_probka(&p, 1000, 0, 0, t, 0); oproznij(t); }
    //
    // 32 przed + wstrzas + powrot (drugi skok) przedluza okno o 1 probke + 32 po
    if (n_sur < POD_PRZED + POD_PO / OBR_T32 || n_sur > POD_PRZED + POD_PO / OBR_T32 + 3 || n_luk) BLAD("okno wstrzasu: %d probek, luk %d", n_sur, n_luk);
    // drugi wstrzas tuz po pierwszym oknie - bez dublowania
    int przed = n_sur;
    podglad_probka(&p, -6000, 0, 0, t, 0); oproznij(t); t += OBR_T32;
    for (int i = 0; i < 100; i++, t += OBR_T32) { podglad_probka(&p, 1000, 0, 0, t, 0); oproznij(t); }
    if (n_sur - przed > POD_PRZED + POD_PO / OBR_T32 + 3) BLAD("drugie okno: %d probek", n_sur - przed);
    // start algorytmu tez otwiera okno
    przed = n_sur;
    podglad_probka(&p, 1000, 0, 0, t, OBR_ZM_START); oproznij(t); t += OBR_T32;
    for (int i = 0; i < 100; i++, t += OBR_T32) { podglad_probka(&p, 1000, 0, 0, t, 0); oproznij(t); }
    if (n_sur - przed < POD_PRZED) BLAD("start nie otworzyl okna: %d", n_sur - przed);

    // 5. tryb 1: tylko stan
    podglad_tryb(&p, POD_STAN, 0);
    n_sur = 0;
    for (int i = 0; i < 100; i++, t += OBR_T32) { podglad_probka(&p, i % 2 ? 9000 : 0, 0, 0, t, 0); oproznij(t); }
    if (n_sur) BLAD("tryb 1 wyslal probki");

    if (!zrzut) printf(bledy ? "TESTY PODGLADU: %d bledow\n" : "TESTY PODGLADU OK\n", bledy);
    return bledy != 0;
}
