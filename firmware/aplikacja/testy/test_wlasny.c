// Testy wlasnego protokolu BLE: jazda -> obroty.c -> wiadomosci -> odczyt jak w liczniku.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../wlasny.h"
static int bledy = 0;
#define BLAD(...) do { printf("BLAD: " __VA_ARGS__); printf("\n"); bledy++; } while (0)
static uint32_t u32(const uint8_t * b) { return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24; }

int main(void)
{
    srand(1);
    // postoj 5 s, rozpedzanie 1 m/s^2 do v, jazda do 40 s, hamowanie 2 m/s^2, postoj do 60 s; potem to samo od nowa
    double vv[] = {2, 4, 7, 11};
    for (int i = 0; i < 4; i++)
    {
        obroty_t o; wlasny_t w; obroty_init(&o); wlasny_init(&w);
        double s = 0, v = 0, c = 2.105, maxodst = 0, ost = 0, t_jedzie = -1, t_stoi = -1, zle = 0; int n1 = 0, n2 = 0, rowno = 0, nr = -1, spj = 0;
        uint32_t ob_pacz = 0, suma_pacz = 0, t_pacz = 0, obr_ost = 0;
        uint32_t z0 = i & 1 ? 0u - 32 * 20 : 0;                // takze przewiniecie zegara w jezdzie
        for (uint32_t k = 0; k < 60 * 32; k++)
        {
            double t = k / 32.0;
            if (t > 5 && t < 40 && v < vv[i]) v += 1.0 / 32; else if (t >= 40 && v > 0) v = v > 2.0 / 32 ? v - 2.0 / 32 : 0;
            s += v / 32;
            if (o.stan == OBR_POSTOJ && !obroty_szybko(&o) && k % 16) ; else
            {
                double fi = 0.4 + s / c * 2 * M_PI, om = v / c * 2 * M_PI;
                int x = (int)(1000 * cos(fi) + om * om * 0.022 / 9.81 * 1000 + rand() % 121 - 60), z = (int)(1000 * sin(fi) + rand() % 121 - 60);
                int zm = obroty_probka(&o, x / 8 * 8, z / 8 * 8, (z0 + k) * OBR_T32);
                wlasny_probka(&w, &o, zm);
            }
            uint8_t b[WL_MAX]; int n, petla = 0;
            while ((n = wlasny_wiadomosc(&w, &o, (z0 + k) * OBR_T32, b)) > 0)
            {
                if (++petla > 2) { BLAD("v=%.0f: wiecej niz 2 wiadomosci naraz", vv[i]); break; }
                if (k % 50 == 7) break;                        // kolejka radia pelna - ta sama wiadomosc pozniej
                wlasny_wyslana(&w, b, (z0 + k) * OBR_T32);
                if ((b[0] & 15) == 1)
                {
                    if (n != 10) BLAD("dlugosc predkosci %d", n);
                    if (nr >= 0 && b[1] != (uint8_t)(nr + 1)) BLAD("numer %d po %d", b[1], nr);
                    nr = b[1]; n1++;
                    if (t - ost > maxodst) maxodst = t - ost;
                    ost = t;
                    uint32_t p = b[2] | b[3] << 8;
                    if (b[0] & 0x10) { spj = 1; if (t_jedzie < 0) t_jedzie = t; } else { if (p) BLAD("stoi, a okres %u", p); if (t > 40 && t_stoi < 0) t_stoi = t; }
                    if (t > 30 && t < 39)
                    {
                        rowno++;
                        double e = p ? fabs(c * 1024 / p - vv[i]) / vv[i] : 1; if (e > zle) zle = e;
                    }
                    obr_ost = u32(&b[4]);
                }
                else
                {
                    uint32_t ob = u32(&b[2]), tz = b[6] | b[7] << 8; n2++;
                    if (n != 8 + 2 * (b[1] - 1) || b[1] < 1 || b[1] > 7) BLAD("paczka: n=%d, dlugosc %d", b[1], n);
                    if (ob_pacz && ob - b[1] != ob_pacz) BLAD("v=%.0f: luka w paczkach %u -> %u (n=%d)", vv[i], ob_pacz, ob, b[1]);
                    uint32_t sum = 0; for (int q = 0; q < b[1] - 1; q++) sum += b[8 + 2 * q] | b[9 + 2 * q] << 8;
                    if (ob_pacz && (uint16_t)(tz - t_pacz) <= sum) BLAD("paczka: czasy nie rosna");
                    ob_pacz = ob; t_pacz = tz; suma_pacz += b[1];
                }
            }
        }
        double obr = s / c;
        printf("  v=%4.1f m/s: jedzie po %.2f s, stoi po %.2f s od zatrzymania, wiadomosci %d + %d paczek, w rownej jezdzie %.1f/s, najdluzsza przerwa %.2f s, blad %.1f %%\n",
               vv[i], t_jedzie - 5, t_stoi - 40 - vv[i] / 2, n1, n2, rowno / 9.0, maxodst, zle * 100);
        if (!spj || t_jedzie - 5 > 1.2) BLAD("jedzie po %.2f s", t_jedzie - 5);
        if (t_stoi < 0 || t_stoi - 40 - vv[i] / 2 > 0.8) BLAD("stoi po %.2f s", t_stoi - 40 - vv[i] / 2);
        if (maxodst > 2.1) BLAD("przerwa %.2f s", maxodst);
        if (zle > 0.06) BLAD("v=%.0f: predkosc w rownej jezdzie o %.1f %% od prawdy", vv[i], zle * 100);
        if (rowno > 9 * 2) BLAD("v=%.0f: %d wiadomosci w 9 s rownej jazdy", vv[i], rowno);
        if (fabs(obr - obr_ost) > 1.5) BLAD("obroty %u, bylo %.1f", obr_ost, obr);
        if (suma_pacz != obr_ost) BLAD("w paczkach %u obrotow z %u", suma_pacz, obr_ost);
    }
    // nikt nie odbiera: paczki nie rosna poza bufor
    {
        obroty_t o; wlasny_t w; obroty_init(&o); wlasny_init(&w); o.stan = OBR_RUCH;
        for (int k = 0; k < 100; k++) { o.obroty++; o.t_zdarz += 300; wlasny_probka(&w, &o, OBR_ZM_OBROT); if (w.n_pacz > WL_PACZKA) BLAD("bufor paczki %d", w.n_pacz); }
    }
    if (bledy) printf("TESTY WLASNY: %d bledow\n", bledy); else printf("TESTY WLASNY OK\n");
    return bledy ? 1 : 0;
}
