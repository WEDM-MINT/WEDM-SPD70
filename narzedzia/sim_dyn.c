// Symulacja kola z dynamicznym odstepem probek: kolo o zadanym obwodzie, profil predkosci, sila odsrodkowa,
// zakres +-16 g, tlumienie i opoznienie filtra akcelerometru (ODR 100/400 Hz, pasmo ODR/9), szum i wstrzasy; probki w chwilach
// z obroty_odstep() - dokladnie ten kod, co w czujniku.
//   gcc -O2 -I firmware/aplikacja -o /tmp/sim narzedzia/sim_dyn.c firmware/aplikacja/obroty.c firmware/aplikacja/wlasny.c -lm
//   /tmp/sim            tabela (obwody 2105 2288 1925, 2-120 km/h, stala / rozpedzanie / hamowanie / wstrzasy)
//   /tmp/sim -t         test (kilka przypadkow, progi) - uruchamia testy.sh
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "obroty.h"
#include "wlasny.h"

#ifdef STARA
#define SKOK 8                      // probka co 8 tykniec 1/256 s; obroty.c z kroku A ma zegar 32 Hz: czas = k / 8
#define CZAS(k) ((k) / 8)
#else
#define SKOK 1
#define CZAS(k) (k)
#endif
#define FS 256                      // krok fizyki: 1/256 s

enum { S_STALA, S_ROZP, S_HAM, S_WSTRZASY };
static const char * nazwy[] = { "stala", "rozp 1,5", "ham 0,3g", "wstrzasy" };

typedef struct {
    int obroty; double prawda;
    int n_probek; double plat_s; double min_na_obr, sr_na_obr; int obr_plat;
    double bl_med, bl_p90, bl_max;     // blad predkosci wyslanej (0xFF70) na plateau, km/h
    int za_szybko, cofniety;
    double max_ob_s;                   // najwiecej odczytow w ciagu 1 s
    double w_ody_gest;                 // udzial odczytow w trybie gestszym
    int ob400;                         // udzial odczytow z ODR 400 Hz (%)
    int obcieta;                       // probki z obcieta os (+-16 g)
} wyn_t;

static double v_prof(int typ, double v, double t, double ham_g)     // m/s; stoi do t=2, plateau do 14 s; ham od 14 s
{
    double a = typ == S_ROZP ? 1.5 : 3.0;            // stala/wstrzasy: szybkie rozpedzenie do v (sim), rozp: 1,5 m/s^2
    if (t < 2) return 0;
    double u = a * (t - 2); if (u > v) u = v;
    if (typ == S_ROZP) { if (t > 2 + v / a + 8) {} }
    double tp = 2 + v / a;                           // koniec rozpedzania
    double t_ham = (typ == S_ROZP ? tp + 8 : (tp + 8 > 14 ? tp + 8 : 14));
    if (typ == S_HAM || typ == S_ROZP) { if (t > t_ham) { double h = (typ == S_HAM ? ham_g : 0.3) * 9.81; u = v - h * (t - t_ham); if (u < 0) u = 0; } }
    if (typ == S_STALA || typ == S_WSTRZASY) { if (t > t_ham) { double h = 3.0; u = v - h * (t - t_ham); if (u < 0) u = 0; } }
    return u;
}

static int cmpd(const void * a, const void * b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }

static wyn_t symuluj(int typ, double kmh, double obwod_m, double rm, int sz, int seed, double ham_g, int tlumienie)
{
    srand(seed);
    wyn_t r; memset(&r, 0, sizeof r);
    obroty_t o; wlasny_t w; obroty_init(&o); wlasny_init(&w);
    double v = kmh / 3.6, fi0 = (rand() % 360) * M_PI / 180, fi = fi0, prawda = 0, vv = 0;
    double t_kon = 2 + v / (typ == S_ROZP ? 1.5 : 3.0) + 8 + 4 + v / 0.3 / 9.81 + 3;           // ham do zera + postoj
    if (typ == S_HAM) t_kon = 2 + v / 3.0 + 8 + v / (ham_g * 9.81) + 4;
    if (t_kon > 90) t_kon = 90;
    uint32_t nast = 0, nsz = 0;
    int ciag_wstrz = 0;
    static double bl[100000]; int nbl = 0;
    static int na_obr[4096]; memset(na_obr, 0, sizeof na_obr);
    double t_pl0 = 2 + v / (typ == S_ROZP ? 1.5 : 3.0) + 2, t_pl1 = (typ == S_ROZP ? 2 + v / 1.5 + 8 : (2 + v / 3.0 + 8 > 14 ? 2 + v / 3.0 + 8 : 14)) - 0.5;
    r.plat_s = t_pl1 - t_pl0;
    uint32_t po = 0, pt = 0, pt32 = 0; int mamy = 0, ost_s[1] = {0}; (void)ost_s; (void)pt32;
    int n1s = 0; uint32_t okno_s = 0; int gest = 0;
    int pl_obr0 = -1;
    for (uint32_t k = 0; k < (uint32_t)(t_kon * FS); k++)
    {
        double t = (double)k / FS;
        vv = v_prof(typ, v, t - 1.0 / (2 * FS), ham_g);
        double wob = vv / obwod_m;                                  // obr/s
        fi += 2 * M_PI * wob / FS; prawda += wob / FS;
        int probkuj;
#ifdef STARA
        probkuj = (k % 8 == 0) && !(o.stan == OBR_POSTOJ && !obroty_szybko(&o) && (k / 8) % 16);
#else
        probkuj = k >= nast;
#endif
        if (!probkuj) continue;
        double f = wob, fc = (
#ifdef STARA
            100.0
#else
            o.odr ? 400.0 : 100.0
#endif
            ) / 9.0, A = tlumienie ? 1 / sqrt(1 + (f / fc) * (f / fc)) : 1, fz = tlumienie ? atan(f / fc) : 0;
        double om = 2 * M_PI * wob, c = om * om * rm / 9.81 * 1000;
        double x = 1000 * A * cos(fi - fz) + c + (sz ? rand() % (2 * sz + 1) - sz : 0), z = 1000 * A * sin(fi - fz) + (sz ? rand() % (2 * sz + 1) - sz : 0);
        if (typ == S_WSTRZASY && t > 2 + v / 3.0 && t < t_pl1 && vv > 0.5)
        {
            if (!ciag_wstrz && rand() % (int)(1 + wob * 3 + 6) == 0) ciag_wstrz = 1 + rand() % 3;      // ok. raz na sekunde
            if (ciag_wstrz) { ciag_wstrz--; x += (rand() % 8001 - 4000) + (rand() % 2000); z += rand() % 8001 - 4000; }
        }
        if (x > 16376 || x < -16384 || z > 16376 || z < -16384) r.obcieta++;
        if (x > 16376) x = 16376; if (x < -16384) x = -16384; if (z > 16376) z = 16376; if (z < -16384) z = -16384;
        int zm = obroty_probka(&o, (int)x / 8 * 8, (int)z / 8 * 8, CZAS(k));
#ifndef STARA
        wlasny_probka(&w, &o, zm);
        nast = k + obroty_odstep(&o, k);
        if (o.odr) r.ob400++;
        if ((int32_t)(o.t_gest - k) > 0) gest++;
#else
        wlasny_probka(&w, &o, zm);
#endif
        r.n_probek++;
        if (t >= okno_s / (double)FS + 1) { if (n1s > (int)r.max_ob_s) r.max_ob_s = n1s; n1s = 0; okno_s = k; }
        n1s++;
        if (t > t_pl0 && t < t_pl1) { if (pl_obr0 < 0) pl_obr0 = (int)prawda; int idx = (int)prawda - pl_obr0; if (idx >= 0 && idx < 4096) na_obr[idx]++; }
        // wysylka wlasnego protokolu jak w main.c
        uint8_t b[WL_MAX]; int n, petla = 0;
        while ((n = wlasny_wiadomosc(&w, &o, CZAS(k), b)) > 0 && petla++ < 2) wlasny_wyslana(&w, b, CZAS(k));
        if (zm)
        {
            uint32_t dn = o.obroty - po; uint16_t dt = (uint16_t)(o.t_zdarz - pt);
            if (mamy && dn && (dt == 0 || dn * obwod_m * 3.6 * 1024 / dt > 150)) r.za_szybko++;
            if (mamy && dt >= 32768) r.cofniety++;
            po = o.obroty; pt = (uint16_t)o.t_zdarz; mamy = 1;
        }
        if (t > t_pl0 && t < t_pl1 && nbl < 100000 && w.okres_wysl)
        {
            double ve = obwod_m * 3.6 * 1024 / w.okres_wysl, vt = vv * 3.6;
            bl[nbl++] = fabs(ve - vt);
        }
    }
    r.obroty = (int)o.obroty; r.prawda = prawda;
    if (nbl) { qsort(bl, nbl, sizeof bl[0], cmpd); r.bl_med = bl[nbl / 2]; r.bl_p90 = bl[nbl * 9 / 10]; r.bl_max = bl[nbl - 1]; }
    else r.bl_med = r.bl_p90 = r.bl_max = 999;
    int cnt = 0, mn = 1 << 30; double sm = 0;
    int ost = (int)(r.plat_s * 0 + 0); (void)ost;
    // obroty plateau: pomijamy pierwszy i ostatni (niepelne)
    int imax = -1; for (int i = 0; i < 4096; i++) if (na_obr[i]) imax = i;
    for (int i = 1; i < imax; i++) { cnt++; sm += na_obr[i]; if (na_obr[i] < mn) mn = na_obr[i]; }
    r.obr_plat = cnt; r.sr_na_obr = cnt ? sm / cnt : 0; r.min_na_obr = cnt ? mn : 0;
    r.w_ody_gest = r.n_probek ? 100.0 * gest / r.n_probek : 0;
    r.ob400 = r.n_probek ? r.ob400 * 100 / r.n_probek : 0;
    return r;
}

int main(int argc, char ** argv)
{
    int test = argc > 1 && !strcmp(argv[1], "-t");
    int tlum = !(argc > 1 && !strcmp(argv[argc - 1], "-bez"));
    double obw[3] = { 2.105, 2.288, 1.925 };
    double kmh[] = { 2, 5, 10, 20, 30, 40, 60, 80, 90, 100, 105, 110, 115, 120 };
    int bledy = 0;
    if (!test)
    {
        printf("# obwod kmh scenariusz | obroty prawda | odczytow/s (sr plateau) na obrot: sr min | gest%% 400Hz%% | blad predkosci med p90 max km/h | obciete\n");
        for (int io = 0; io < 3; io++)
            for (unsigned iv = 0; iv < sizeof kmh / sizeof kmh[0]; iv++)
                for (int ty = 0; ty < 4; ty++)
                {
                    wyn_t r = symuluj(ty, kmh[iv], obw[io], 0.022, 60, 1, 0.3, tlum);
                    double ods = r.n_probek / ((double)r.n_probek ? 1 : 1);
                    (void)ods;
                    printf("%.3f %3.0f %-8s | %4d %7.1f | max %3.0f/s | %5.1f %4.0f | %3.0f %3d | %5.2f %5.2f %6.2f | %d%s\n", obw[io], kmh[iv], nazwy[ty], r.obroty, r.prawda, r.max_ob_s, r.sr_na_obr, r.min_na_obr, r.w_ody_gest, r.ob400, r.bl_med, r.bl_p90, r.bl_max, r.obcieta, (r.za_szybko || r.cofniety) ? " ZLE" : "");
                }
        return 0;
    }
    // test: stala predkosc, 3 obwody, kilka predkosci
    double kt[] = { 2, 5, 20, 40, 60 };       // 2 km/h: - przy zbyt gestych odczytach nie liczylo nic
    for (int io = 0; io < 3; io++)
        for (int iv = 0; iv < 5; iv++)
            for (int s = 1; s <= 4; s++)
            {
                wyn_t r = symuluj(S_STALA, kt[iv], obw[io], 0.022, 60, s, 0.3, 1);
                if (r.za_szybko || r.cofniety) { printf("BLAD: sim %.3f m %.0f km/h: zdarzenia zle %d %d\n", obw[io], kt[iv], r.za_szybko, r.cofniety); bledy++; }
                if (fabs(r.obroty - r.prawda) > (kt[iv] < 5 ? 1.5 : 3)) { printf("BLAD: sim %.3f m %.0f km/h: obrotow %d, prawda %.1f\n", obw[io], kt[iv], r.obroty, r.prawda); bledy++; }
                // srednio 8; w pojedynczym obrocie 7-9 (chwila odczytu wzgledem poczatku obrotu)
                if (r.obr_plat > 3 && (r.min_na_obr < 7 || r.sr_na_obr < 7.9)) { printf("BLAD: sim %.3f m %.0f km/h: odczytow na obrot min %.0f, srednio %.2f (ma byc 7 i 8)\n", obw[io], kt[iv], r.min_na_obr, r.sr_na_obr); bledy++; }
                if (r.bl_p90 > (kt[iv] > 30 ? 4.0 : 2.0)) { printf("BLAD: sim %.3f m %.0f km/h: blad predkosci p90 %.2f km/h\n", obw[io], kt[iv], r.bl_p90); bledy++; }
            }
    printf(bledy ? "TESTY SYMULACJI: %d bledow\n" : "TESTY SYMULACJI OK\n", bledy);
    return bledy != 0;
}
