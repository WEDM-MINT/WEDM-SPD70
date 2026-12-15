// Doliczanie obrotow przy hamowaniu, serie krotkich postojow, reszta obrotu, START od
// 2 probek, odnowa odniesienia na postoju, okno rytmu obrotow. Wiele losowan szumu zamiast jednego srand(1).
// obroty.c dolaczony wprost (testy funkcji static: okno_min, okno_za_pozno, wyslij_obrot).
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "../obroty.c"
#include "../wlasny.h"
static int bledy = 0;
#define BLAD(...) do { printf("BLAD: " __VA_ARGS__); printf("\n"); bledy++; } while (0)
#define C_KOLA 2.105
#define LOSOWAN 24
#define HZ 32                   // probki testu co 1/32 s (jak nagrania); zegar czujnika 256 Hz: czas = k * OBR_T32

static int szum(int s) { return s ? rand() % (2 * s + 1) - s : 0; }
// probka czujnika 2,2 cm od osi przy kacie fi (obroty * 2 pi) i predkosci w (obr/s); noc: szum mg
static int probka(obroty_t * o, double fi, double w, int sz, uint32_t k)
{
    double om = 2 * M_PI * w, c = om * om * 0.022 / 9.81 * 1000;
    int x = (int)(1000 * cos(fi) + c + szum(sz)), z = (int)(1000 * sin(fi) + szum(sz));
    if (x > 16000) x = 16000; if (x < -16000) x = -16000;
    return obroty_probka(o, x / 8 * 8, z / 8 * 8, k * OBR_T32);
}

// Kolo z profilu predkosci v(t) [obr/s]: wszystkie probki co tykniecie (tryb w ruchu) i co 16. na postoju (jak main.c).
typedef double (*profil_t)(double t, const double * p);
typedef struct { uint32_t obroty; double prawda; int za_szybko, cofniety, stop_z_obr, par_ponad_20, n_start, start_krotki, start_dlugi; double max_kmh; } wyn_t;
static wyn_t symuluj(profil_t pf, const double * p, double t_kon, int seed, int sz, double limit_pary)
{
    srand(seed);
    obroty_t o; obroty_init(&o);
    wyn_t r = {0};
    double fi = (rand() % 360) * M_PI / 180, w = 0;
    uint32_t po = 0, pt = 0, pt32 = 0; int mamy = 0;
    for (uint32_t k = 0; k < (uint32_t)(t_kon * HZ); k++)
    {
        for (int q = 0; q < 8; q++) { w = pf(k / (double)HZ - (7 - q) / 256.0, p); fi += 2 * M_PI * w / 256; r.prawda += w / 256; }
        if (o.stan == OBR_POSTOJ && !obroty_szybko(&o) && k % 16) continue;
        int zm = probka(&o, fi, w, sz, k);
        if (!zm) continue;
        uint32_t dn = o.obroty - po;
        if (zm & OBR_ZM_START)
        {
            r.n_start++;
            if (mamy && dn) { if ((int32_t)(o.t_zdarz - pt32) <= 2048) r.start_krotki++; else r.start_dlugi++; }   // obrot doliczony z reszty przy START
        } uint16_t dt = (uint16_t)(o.t_zdarz - pt);
        if (mamy && (zm & OBR_ZM_STOP) && dn) r.stop_z_obr++;
        if (mamy && dn)
        {
            double v = dt ? dn * C_KOLA * 3.6 * 1024 / dt : 9999;
            if (v > r.max_kmh) r.max_kmh = v;
            if (v > limit_pary) r.par_ponad_20++;
            if (v > 150) r.za_szybko++;
        }
        if (mamy && dt >= 32768) r.cofniety++;
        po = o.obroty; pt = (uint16_t)o.t_zdarz; pt32 = o.t_zdarz; mamy = 1;
    }
    r.obroty = o.obroty;
    return r;
}

// 1. rozpedzanie a [obr/s^2] do f, jazda, hamowanie d do zera w t_h, postoj
static double prof_ham(double t, const double * p)    // p: f, a, t_hamowania, d
{
    double f = p[0], a = p[1], th = p[2], d = p[3];
    if (t < 2) return 0;
    double v = a * (t - 2); if (v > f) v = f;
    if (t > th) { double vh = a * (th - 2); if (vh > f) vh = f; v = vh - d * (t - th); if (v < 0) v = 0; }
    return v;
}

// jazda 1 obr/s przez `jedzie` s, potem nagle stoi `stoi` s, w kolko (kazdy przejazd konczy sie ulamkiem obrotu)
static double prof_cykle(double t, const double * p)
{
    double stoi = p[0], jedzie = p[1], v = p[2];
    if (t < 2) return 0;
    double c = fmod(t - 2, stoi + jedzie);
    if (c < stoi) return 0;
    double u = 3 * (c - stoi); return u < v ? u : v;
}
typedef struct { double t0, v, t1; } cykl_t;
static cykl_t sched[100];
static double t_serii;
static double prof_serii(double t, const double * p)
{
    (void)p;
    for (int i = 0; i < 100; i++)
    {
        double a = sched[i].t0, b = sched[i].t1, v = sched[i].v;
        if (t < a) return 0;
        if (t < a + v / 0.47) return 0.47 * (t - a);
        if (t < b) return v;
        if (t < b + v / 0.7) return v - 0.7 * (t - b);
    }
    return 0;
}

int main(void)
{
    // --- 1. hamowanie 0,6 g z 45 km/h (5,94 obr/s) i 0,3 g z 60 km/h: obrotow nie wiecej niz naprawde
    double ham[][4] = { {45 / 3.6 / C_KOLA, 1.5, 11, 0.6 * 9.81 / C_KOLA}, {45 / 3.6 / C_KOLA, 1.5, 11, 0.3 * 9.81 / C_KOLA}, {60 / 3.6 / C_KOLA, 1.5, 12, 0.3 * 9.81 / C_KOLA} };
    for (int h = 0; h < 3; h++)
    {
        int zle = 0, pary = 0; double sr = 0, mx = -99;
        for (int s = 1; s <= LOSOWAN; s++)
        {
            wyn_t r = symuluj(prof_ham, ham[h], 24, s, 60, 150);
            double e = (double)r.obroty - r.prawda; sr += e; if (e > mx) mx = e;
            if (e > 2.5 || e < -2.5) zle++;
            pary += r.za_szybko + r.cofniety + r.stop_z_obr;
        }
        printf("  hamowanie od %.1f obr/s, %.2f g: nadmiar obrotow srednio %+.2f, najwiecej %+.1f, poza +-2,5 w %d z %d\n", ham[h][0], ham[h][3] * C_KOLA / 9.81, sr / LOSOWAN, mx, zle, LOSOWAN);
        // 0,6 g z 45 km/h: srodek okregu przy 5 probkach na obrot nie nadaza za spadkiem odsrodkowej - zostaje nadmiar do kilku
        // obrotow (HEAD przed srednio +5,5, do +16); granice tego przypadku luzniejsze, reszta scisle
        if (h == 0 ? (sr / LOSOWAN > 3.5 || mx > 6.5) : zle > 0) BLAD("hamowanie %d: nadmiar srednio %+.2f, najwiecej %+.1f", h, sr / LOSOWAN, mx);
        if (pary) BLAD("hamowanie %d: zdarzen zlych %d (ponad 150 km/h, cofniety czas, STOP z obrotami)", h, pary);
    }
    // --- 2. 100 krotkich postojow (rower prowadzony / swiatla): obroty zgodne z prawda, zadna para zdarzen ponad 20 km/h
    {
        uint32_t z = 12345; double t = 2;
        for (int i = 0; i < 100; i++)
        {
            z = z * 1103515245u + 12345u; double stoi = 1 + (z >> 16) % 300 / 100.0;
            z = z * 1103515245u + 12345u; double v = (6 + (z >> 16) % 7) / 3.6 / C_KOLA;           // 6-12 km/h
            z = z * 1103515245u + 12345u; double jedzie = 1 + (z >> 16) % 200 / 100.0;
            sched[i].t0 = t + stoi; sched[i].v = v; sched[i].t1 = sched[i].t0 + v / 0.47 + jedzie;   // rozpedzanie ok. 1 m/s^2
            t = sched[i].t1 + v / 0.7;                                                               // hamowanie ok. 1,5 m/s^2
        }
        t_serii = t + 3;
        int zle = 0, pary = 0, maxp = 0; double sr = 0, mn = 99, mx = -99;
        for (int s = 1; s <= LOSOWAN; s++)
        {
            wyn_t r = symuluj(prof_serii, NULL, t_serii, s, 60, 20);
            double e = (double)r.obroty - r.prawda; sr += e; if (e < mn) mn = e; if (e > mx) mx = e;
            if (e > 4 || e < -0.02 * r.prawda - 4) zle++;
            pary += r.par_ponad_20 + r.za_szybko + r.cofniety + r.stop_z_obr; if (r.par_ponad_20 > maxp) maxp = r.par_ponad_20;
        }
        printf("  100 postojow: czas %.0f s, roznica srednio %+.1f (od %+.1f do %+.1f), par ponad 20 km/h %d, zle losowania %d z %d\n", t_serii, sr / LOSOWAN, mn, mx, pary, zle, LOSOWAN);
        if (zle > 0 || pary) BLAD("100 postojow: zle losowania %d, zdarzen zlych %d", zle, pary);
    }
    // --- 3. reszta obrotu: ulamki sprzed postojow dolicza dopiero START po postoju dluzszym niz 2 s;
    // po krotkim para (obrot, czas od STOP) dawala skok CSC (do 242 km/h)
    {
        double kr[3] = {1.0, 1.7, 1.0}, dl[3] = {3.0, 1.7, 1.0};          // postoj 1 s (krotki) i 3 s (dlugi)
        int skr = 0, sdl = 0, zle = 0; double mx = 0;
        for (int s = 1; s <= LOSOWAN; s++)
        {
            wyn_t a = symuluj(prof_cykle, kr, 40, s, 60, 20), b = symuluj(prof_cykle, dl, 40, s, 60, 20);
            skr += a.start_krotki; sdl += b.start_dlugi;
            if (a.max_kmh > mx) mx = a.max_kmh; if (b.max_kmh > mx) mx = b.max_kmh;
            if (a.par_ponad_20 || b.par_ponad_20 || a.za_szybko || b.za_szybko) zle++;
            // krotkie postoje: ulamki czekaja w reszcie (najwyzej ok. 1 obrot ponizej prawdy), dlugie je doliczaja
            double ea = (double)a.obroty - a.prawda, eb = (double)b.obroty - b.prawda;
            if (ea > 1 || ea < -(double)a.n_start - 2 || fabs(eb) > 3) zle++;
            if (s == 1) printf("    losowanie 1: krotkie postoje %+.1f obrotu (%d startow), dlugie %+.1f\n", ea, a.n_start, eb);
        }
        printf("  reszta: START z doliczonym obrotem po postoju 1 s: %d (ma byc 0), po 3 s: %d, najszybsza para %.0f km/h, zle %d\n", skr, sdl, mx, zle);
        if (skr || !sdl || zle) BLAD("reszta: krotki %d, dlugi %d, zle %d", skr, sdl, zle);
    }
    // --- 4. START dopiero od 2 zgodnych probek: pojedyncze uderzenie nie rusza, 2 probki w te sama strone tak
    {
        for (int wariant = 0; wariant < 3; wariant++)
        {
            obroty_t o; obroty_init(&o); srand(7 + wariant);
            uint32_t k = 0; int start = 0;
            for (; k < 40; k++) probka(&o, 0.3, 0, 60, k);                         // postoj
            // wariant 0: jedna probka 90 st. i z powrotem; 1: dwie w te sama strone; 2: 90 st. i -57 st. (przeciwna strona)
            double kat[3][4] = { {0.3 + M_PI / 2, 0.3, 0.3, 0.3}, {0.3 + M_PI / 2, 0.3 + M_PI / 2 + 0.2, 0.3 + M_PI / 2 + 0.4, 0.3 + M_PI / 2 + 0.7}, {0.3 + M_PI / 2, 0.3 - 1.0, 0.3, 0.3} };
            for (int i = 0; i < 4; i++, k++) start += (probka(&o, kat[wariant][i], 0, 60, k) & OBR_ZM_START) != 0;
            int ocz = wariant == 1;
            if (start != ocz || (o.stan == OBR_RUCH) != ocz) BLAD("START od 2 probek, wariant %d: start %d, ma byc %d", wariant, start, ocz);
        }
    }
    // --- 5. postoj: kolo obrocone o 45 st. i zostawione - po ok. 1,5 s nowe odniesienie, odczyty znow rzadkie
    for (int s = 1; s <= 8; s++)
    {
        obroty_t o; obroty_init(&o); srand(s);
        int n_pelnych = 0; double t_wr = -1;
        for (uint32_t k = 0; k < 20 * HZ; k++)
        {
            double t = (double)k / HZ, fi = 0.3 + (t < 4 ? 0 : t < 4.5 ? (t - 4) / 0.5 * M_PI / 4 : M_PI / 4);
            if (o.stan == OBR_POSTOJ && !obroty_szybko(&o) && k % 16) continue;
            int zm = probka(&o, fi, 0, 60, k);
            if (zm) BLAD("postoj po obrocie 45 st.: zdarzenie %d w %.2f s", zm, t);
            if (t > 4.6 && obroty_szybko(&o)) n_pelnych++; else if (t > 4.6 && t_wr < 0) t_wr = t;
        }
        if (t_wr < 0 || t_wr > 4.5 + 2.6) BLAD("postoj po obrocie 45 st.: pelne odczyty do %.2f s (ma byc do ok. 2,5 s po obrocie)", t_wr);
        if (s == 1) printf("  kolo obrocone o 45 st.: rzadkie odczyty od %.2f s (obrot do 4,5 s), pelnych odczytow %d\n", t_wr, n_pelnych);
    }
    // --- 6. obroty_budz po dlugim snie: czas zdarzen = teraz, start zerowany
    {
        obroty_t o; obroty_init(&o);
        o.stan = OBR_RUCH; o.start = 1; o.kand = 1; o.dlug = 3; o.t_zdarz = 5000; o.t_prawdz = 5000; o.zgodne = 1;
        obroty_budz(&o, 100000);
        if (o.stan != OBR_POSTOJ || o.start || o.kand || o.dlug || o.zgodne || o.t_zdarz != 100000u * OBR_T1024 || o.t_prawdz != o.t_zdarz) BLAD("obroty_budz: stan %d start %d t_zdarz %u", o.stan, o.start, o.t_zdarz);
    }
    // --- 7. okno rytmu obrotow: za wczesnie - czas na brzegu okna, obrot zostaje; za pozno - doliczony zgubiony
    {
        uint32_t p = 194;                                         // 40 km/h, kolo 2,105 m
        if (okno_za_pozno(p, 214)) BLAD("okno: hamowanie 0,55 g z 40 km/h uznane za za pozne");
        if (!okno_za_pozno(p, 250)) BLAD("okno: hamowanie 1,2 g z 40 km/h nie uznane za za pozne");
        if (okno_za_pozno(p, p)) BLAD("okno: rowny odstep za pozny");
        uint32_t m = okno_min(p);
        if (m < 180 || m > 192) BLAD("okno_min(194) = %u", m);
        obroty_t o; obroty_init(&o);                              // za wczesnie o 17 (< 1/4 odstepu): czas na brzeg okna
        o.okres_v = p; o.t_prawdz = 1000; o.t_zdarz = 1000; o.obroty = 10;
        wyslij_obrot(&o, 1000 + m - 17, 1);
        if (o.obroty != 11 || o.t_zdarz != 1000 + m) BLAD("okno za wczesnie: obroty %u, czas %u (ma byc %u)", o.obroty, o.t_zdarz, 1000 + m);
        obroty_init(&o);                                          // za wczesnie o 80 (> 1/4): bez przesuwania, obrot zostaje
        o.okres_v = p; o.t_prawdz = 1000; o.t_zdarz = 1000; o.obroty = 10;
        wyslij_obrot(&o, 1000 + m - 80, 1);
        if (o.obroty != 11 || o.t_zdarz > 1000 + m - 70) BLAD("okno bardzo wczesnie: obroty %u, czas %u", o.obroty, o.t_zdarz);
        obroty_init(&o);                                          // za pozno: odstep 2 obrotow, kolo wirtualne nadal w starym tempie
        o.okres_v = p; o.t_prawdz = 1000; o.t_zdarz = 1000; o.obroty = 10; o.wv = (int32_t)((uint32_t)OBR_PELNY * 256 * 1024u / p);
        wyslij_obrot(&o, 1000 + 2 * p, 1);
        if (o.obroty != 12) BLAD("okno za pozno: obroty %u (ma byc 12 - zgubiony doliczony)", o.obroty);
        obroty_init(&o);                                          // za pozno, ale kolo wirtualne wolniejsze (hamowanie): bez doliczania
        o.okres_v = p; o.t_prawdz = 1000; o.t_zdarz = 1000; o.obroty = 10; o.wv = (int32_t)((uint32_t)OBR_PELNY * 256 * 1024u / (3 * p));
        wyslij_obrot(&o, 1000 + 2 * p, 1);
        if (o.obroty != 11) BLAD("okno za pozno przy wolnym kole: obroty %u (ma byc 11)", o.obroty);
    }
    // --- 8. opoznienie predkosci 0xFF70 przy rozpedzaniu 1 i 2 m/s^2 (z miejsca do 30 km/h): chwila, w ktorej wyslana
    // predkosc dochodzi do 10 i 20 km/h, wzgledem prawdziwej. Wiele losowan szumu.
    for (int ia = 0; ia < 2; ia++)
    {
        double acc = (ia ? 2.0 : 1.0) / C_KOLA, lag[2] = {0, 0}, mx[2] = {0, 0}; int ile = 0;
        for (int s = 1; s <= LOSOWAN; s++)
        {
            srand(s);
            obroty_t o; wlasny_t w; obroty_init(&o); wlasny_init(&w);
            double fi = (rand() % 360) * M_PI / 180, v = 0, tw[2] = {-1, -1}, tp[2] = {-1, -1}, lv[2] = {10, 20};
            for (uint32_t k = 0; k < 14 * HZ; k++)
            {
                double t = (double)k / HZ;
                for (int q = 0; q < 8; q++) { double tt = t - (7 - q) / 256.0; v = tt > 3 ? acc * (tt - 3) : 0; if (v > 30 / 3.6 / C_KOLA) v = 30 / 3.6 / C_KOLA; fi += 2 * M_PI * v / 256; }
                if (!(o.stan == OBR_POSTOJ && !obroty_szybko(&o) && k % 16))
                { int zm = probka(&o, fi, v, 60, k); wlasny_probka(&w, &o, zm); }
                uint8_t b[WL_MAX]; int n;
                while ((n = wlasny_wiadomosc(&w, &o, k * OBR_T32, b)) > 0) wlasny_wyslana(&w, b, k * OBR_T32);
                double kmh = w.okres_wysl ? C_KOLA * 3.6 * 1024 / w.okres_wysl : 0, vp = v * C_KOLA * 3.6;
                for (int i = 0; i < 2; i++) { if (tp[i] < 0 && vp >= lv[i]) tp[i] = t; if (tw[i] < 0 && kmh >= lv[i]) tw[i] = t; }
            }
            if (tw[0] < 0 || tw[1] < 0) { BLAD("0xFF70 rozpedzanie %.0f m/s2: predkosc nie doszla do %.0f km/h", ia ? 2.0 : 1.0, tw[0] < 0 ? 10.0 : 20.0); continue; }
            ile++;
            for (int i = 0; i < 2; i++) { double l = tw[i] - tp[i]; lag[i] += l; if (l > mx[i]) mx[i] = l; }
        }
        printf("  0xFF70 rozpedzanie %.0f m/s2: opoznienie przy 10 km/h %.2f s (najw. %.2f), przy 20 km/h %.2f s (najw. %.2f)\n", ia ? 2.0 : 1.0, lag[0] / ile, mx[0], lag[1] / ile, mx[1]);
        if (mx[0] > 1.2 || mx[1] > 1.2) BLAD("0xFF70 rozpedzanie: opoznienie ponad 1,2 s");
    }
    printf(bledy ? "TESTY V29: %d bledow\n" : "TESTY V29 OK\n", bledy);
    return bledy != 0;
}
