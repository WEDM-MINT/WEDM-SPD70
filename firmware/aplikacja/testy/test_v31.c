// Blad predkosci protokolu wlasnego na stalych predkosciach, obroty_odstep (ruch, postoj,
// predkosc wirtualna, rozgesczanie, ODR), czasy protokolu wlasnego (WL_CO, WL_ILE). Kazdy warunek wlasciwie "zabija" mutacje
// (patrz mutacje.sh: ODR odwrocony, t_gest odwrocony, OBR_ODSTEP_MAX, postoj, WL_ILE/WL_CO, mniejsza predkosc).
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include "../obroty.h"
#include "../wlasny.h"
static int bledy = 0;
#define BLAD(...) do { bledy++; printf("BLAD: " __VA_ARGS__); printf("\n"); } while (0)

// Kolo z fizyka: predkosc (obr/s) w funkcji czasu, probki w chwilach z obroty_odstep (jak w czujniku)
typedef struct { obroty_t o; wlasny_t w; double fi, wob; uint32_t nast; double rm; int szum; } sym_t;
static void sym_init(sym_t * s, double fi0, int seed)
{
    obroty_init(&s->o); wlasny_init(&s->w); s->fi = fi0; s->wob = 0; s->nast = 0; s->rm = 0.022; s->szum = 60; srand((unsigned)seed);
}
// jeden krok 1/256 s przy predkosci kola wob; zwraca 1, gdy bylo probkowanie
static int sym_krok(sym_t * s, uint32_t k, double wob, int wstrzas)
{
    s->fi += 2 * M_PI * wob / OBR_HZ;
    if (k < s->nast) return 0;
    double om = 2 * M_PI * wob, c = om * om * s->rm / 9.81 * 1000;
    double x = 1000 * cos(s->fi) + c + (rand() % (2 * s->szum + 1) - s->szum), z = 1000 * sin(s->fi) + (rand() % (2 * s->szum + 1) - s->szum);
    if (wstrzas) x += 6000;
    if (x > 16376) x = 16376; if (x < -16384) x = -16384; if (z > 16376) z = 16376; if (z < -16384) z = -16384;
    int zm = obroty_probka(&s->o, (int)x / 8 * 8, (int)z / 8 * 8, k);
    wlasny_probka(&s->w, &s->o, zm);
    s->nast = k + obroty_odstep(&s->o, k);
    return 1;
}
static double profil(double t, double wob) { return t < 2 ? 0 : (t < 2 + wob / 1.4 ? 1.4 * (t - 2) : wob); }   // 1,4 obr/s2 = 3 m/s2

int main(void)
{
    // 0. wartosci ustalone podane liczbami, nie makrami - inaczej test zgadzalby sie z kazda zmiana
    if (OBR_HZ != 256) BLAD("OBR_HZ %d", OBR_HZ);
    if (OBR_ODSTEP_MAX != 16) BLAD("OBR_ODSTEP_MAX %d tykniec (ma byc 16 = 16 odczytow/s)", OBR_ODSTEP_MAX);
    if (OBR_ODSTEP_POSTOJ != 128 || OBR_ODSTEP_PO_STOPIE != 32 || OBR_ODSTEP_RUSZ != 4 || OBR_POSTOJ_GESTO != 2560)
        BLAD("postoj: %d %d %d %d (ma byc 128 32 4 2560)", OBR_ODSTEP_POSTOJ, OBR_ODSTEP_PO_STOPIE, OBR_ODSTEP_RUSZ, (int)OBR_POSTOJ_GESTO);
    if (WL_CO != 64 || WL_ZYCIE != 512 || WL_ILE != 48 || WL_OKNO != 80 || WL_PROG != 6 || WL_WRACA != 8)
        BLAD("protokol wlasny: WL_CO %d WL_ZYCIE %d WL_ILE %d WL_OKNO %d WL_PROG %d WL_WRACA %d (ma byc 64 512 48 80 6 8)", WL_CO, WL_ZYCIE, WL_ILE, WL_OKNO, WL_PROG, WL_WRACA);
    // 1. blad predkosci wysylanej (okres z protokolu wlasnego) na stalych predkosciach 10-100 km/h
    // Rozdzielczosc okresu 1/1024 s = krok v^2/(obwod*3,6*1024); dopuszczalny blad 0,45 km/h (szum kata) + 1 krok.
    // Przed poprawka (dzielenie calkowite ucinalo roznice < 8 jednostek): 40 km/h 1,0; 60 km/h 2,5; 80 km/h 4,7 km/h.
    double obwody[] = { 2.105, 1.925 };
    for (int io = 0; io < 2; io++)
        for (int kmh = 10; kmh <= (io ? 90 : 100); kmh += 10)      // 24" (1925 mm): powyzej 90 km/h os X obcieta (+-16 g)
            for (int seed = 1; seed <= 3; seed++)
            {
                double obw = obwody[io], wob = kmh / 3.6 / obw, mx = 0;
                int n = 0;
                sym_t s; sym_init(&s, seed, seed);
                uint32_t k_pl = (uint32_t)(256 * (2 + wob / 1.4 + 3));     // 3 s po koncu rozpedzania
                for (uint32_t k = 0; k < k_pl + 256 * 8; k++)
                {
                    if (!sym_krok(&s, k, profil(k / 256.0, wob), 0)) continue;
                    if (k > k_pl && s.w.okres) { double e = fabs(obw * 3.6 * 1024 / s.w.okres - kmh); if (e > mx) mx = e; n++; }
                }
                double krok = kmh * kmh / (obw * 3.6 * 1024), lim = 0.45 + krok;
                if (n < 50) BLAD("predkosc %.3f m %d km/h seed %d: za malo wynikow (%d)", obw, kmh, seed, n);
                else if (mx > lim) BLAD("predkosc %.3f m %d km/h seed %d: blad %.2f km/h > %.2f", obw, kmh, seed, mx, lim);
            }

    // 2. obroty_odstep: wieksza z predkosci (zmierzona w, kolo wirtualne wv/256), ograniczenie OBR_ODSTEP_MAX, minimum 1
    {
        obroty_t o; obroty_init(&o); o.stan = OBR_RUCH;
        uint32_t t = 5000;
        int32_t w12 = 17280;                       // 3 obr/s w 1/16 st./s: 5760 * 3
        o.w = w12; o.wv = 0;
        uint32_t a = obroty_odstep(&o, t);
        o.w = 0; o.wv = (int32_t)w12 * 256;
        uint32_t b = obroty_odstep(&o, t);
        o.w = w12; o.wv = (int32_t)w12 * 256;
        uint32_t c = obroty_odstep(&o, t);
        if (a != b || a != c) BLAD("odstep: w/wv rozne: %u %u %u", a, b, c);
        // 3 obr/s, 8 na obrot = 24/s -> 256/24 = 10,67 -> 10 (ulamek przechodzi dalej)
        if (a != 10) BLAD("odstep 3 obr/s: %u tykniec (ma byc 10)", a);
        // wieksza z dwoch: wolne w, szybkie wv i odwrotnie - ten sam wynik co dla szybkiej
        o.w = 1000; o.wv = (int32_t)w12 * 256;
        if (obroty_odstep(&o, t) != a) BLAD("odstep: wolne w + szybkie wv ma dac %u, jest %u", a, obroty_odstep(&o, t));
        o.w = w12; o.wv = 256000;
        if (obroty_odstep(&o, t) != a) BLAD("odstep: szybkie w + wolne wv ma dac %u, jest %u", a, obroty_odstep(&o, t));
        o.w = -w12; o.wv = 100;
        if (obroty_odstep(&o, t) != a) BLAD("odstep: ujemna predkosc %u zamiast %u", obroty_odstep(&o, t), a);
        o.w = 0; o.wv = -(int32_t)w12 * 256;
        if (obroty_odstep(&o, t) != a) BLAD("odstep: ujemne wv %u zamiast %u", obroty_odstep(&o, t), a);
        // bardzo wolno: dokladnie OBR_ODSTEP_MAX (16 odczytow/s); w = 0 tez
        o.w = 500; o.wv = 0;
        if (obroty_odstep(&o, t) != OBR_ODSTEP_MAX) BLAD("odstep wolny: %u zamiast %u", obroty_odstep(&o, t), (unsigned)OBR_ODSTEP_MAX);
        o.w = 0; o.wv = 0;
        if (obroty_odstep(&o, t) != OBR_ODSTEP_MAX) BLAD("odstep w=0: %u zamiast %u", obroty_odstep(&o, t), (unsigned)OBR_ODSTEP_MAX);
        // 17,5 obr/s (120 km/h na 24"): odstep >= 1 i okolo 1
        o.w = 17 * 5760 + 2880; o.wv = 0;
        uint32_t m = obroty_odstep(&o, t);
        if (m != 1) BLAD("odstep 17,5 obr/s: %u (ma byc 1)", m);
        // po wstrzasie: t_gest w przyszlosci -> dwa stopnie wyzej (16 na obrot = 5,33); w przeszlosci (takze po przewinieciu) -> bez zmiany
        o.w = w12; o.wv = 0; o.t_gest = t + 10;
        uint32_t g = obroty_odstep(&o, t);
        if (g != 5) BLAD("odstep po wstrzasie: %u zamiast 5", g);
        o.t_gest = t - 1;
        if (obroty_odstep(&o, t) != a) BLAD("odstep: t_gest w przeszlosci nie wylaczyl gestych");
        o.t_gest = 0xFFFFFFF0u; t = 5;               // przewiniecie 32-bitowe: t_gest tuz przed, t za przewinieciem -> w przeszlosci
        if (obroty_odstep(&o, t) != a) BLAD("odstep: t_gest przed przewinieciem uznany za przyszlosc");
        o.t_gest = 20; t = 0xFFFFFFF0u;              // t_gest za przewinieciem, t przed -> w przyszlosci
        if (obroty_odstep(&o, t) != 5) BLAD("odstep: t_gest po przewinieciu uznany za przeszlosc");
    }

    // 3. postoj: 8/s przez 10 s po zatrzymaniu, potem 2/s; wyraznie inna probka -> 64/s od razu; przewiniecie 32-bitowe
    {
        uint32_t bazy[] = { 1000, 0xFFFFFF00u };
        for (int b = 0; b < 2; b++)
        {
            obroty_t o; obroty_init(&o); o.stan = OBR_POSTOJ; o.t_stop = bazy[b]; o.kat = o.kat_ref = 0; o.dmg = 0;
            uint32_t t0 = bazy[b];
            if (obroty_odstep(&o, t0 + 5) != OBR_ODSTEP_PO_STOPIE) BLAD("postoj %d: tuz po stopie %u", b, obroty_odstep(&o, t0 + 5));
            if (obroty_odstep(&o, t0 + OBR_POSTOJ_GESTO - 1) != OBR_ODSTEP_PO_STOPIE) BLAD("postoj %d: tuz przed 10 s", b);
            if (obroty_odstep(&o, t0 + OBR_POSTOJ_GESTO) != OBR_ODSTEP_POSTOJ) BLAD("postoj %d: po 10 s %u", b, obroty_odstep(&o, t0 + OBR_POSTOJ_GESTO));
            if (obroty_odstep(&o, t0 + 600 * 256) != OBR_ODSTEP_POSTOJ) BLAD("postoj %d: po 10 min", b);
            o.kat = 400;                              // kat odszedl od odniesienia o ponad SPOKOJ - kolo sie rusza
            if (obroty_odstep(&o, t0 + 600 * 256) != OBR_ODSTEP_RUSZ) BLAD("postoj %d: ruch po dlugim postoju - ma byc 64/s", b);
            o.kat = 0; o.dmg = 400;                   // sam wektor drgnal (szybkie kolo, aliasing)
            if (obroty_odstep(&o, t0 + 600 * 256) != OBR_ODSTEP_RUSZ) BLAD("postoj %d: drgniecie wektora - ma byc 64/s", b);
        }
        if (OBR_ODSTEP_POSTOJ < OBR_HZ / 2) BLAD("postoj: nie czesciej niz co 0,5 s (OBR_ODSTEP_POSTOJ)");
    }

    // 4. ODR i rozgeszczenie w symulacji: 100 km/h -> 400 Hz, 10 km/h -> 100 Hz, w histerezie bez zmiany; szok -> gesciej, potem wraca
    {
        double obw = 2.105;
        sym_t s; sym_init(&s, 0.3, 1);
        double wob = 100 / 3.6 / obw;
        for (uint32_t k = 0; k < 256 * 10; k++) sym_krok(&s, k, profil(k / 256.0, wob), 0);
        if (!s.o.odr) BLAD("ODR: przy 100 km/h ma byc 400 Hz");
        sym_t s2; sym_init(&s2, 0.3, 1);
        double wob2 = 10 / 3.6 / obw;
        for (uint32_t k = 0; k < 256 * 10; k++) sym_krok(&s2, k, profil(k / 256.0, wob2), 0);
        if (s2.o.odr) BLAD("ODR: przy 10 km/h ma byc 100 Hz");
        // histereza: rozpedzanie 5 -> 110 km/h i hamowanie z powrotem; ODR zalacza sie od odstepu <= 3, wylacza od >= 6 - czyli przy
        // wyzszej predkosci niz wylacza (bez migotania)
        {
            sym_t h; sym_init(&h, 0.3, 3);
            double vmax = 110 / 3.6 / obw / 1.0; uint32_t kk = 0; int flips_gora = 0, flips_dol = 0, ost = 0; double v_gora = 0, v_dol = 0;
            for (; kk < 256 * 40; kk++)
            {
                double tt = kk / 256.0, wob = tt < 2 ? 0.1 : tt < 22 ? 0.1 + (vmax - 0.1) * (tt - 2) / 20 : vmax - (vmax - 0.1) * (tt - 22) / 18;
                sym_krok(&h, kk, wob, 0);
                if (h.o.odr != ost) { if (h.o.odr) { flips_gora++; v_gora = wob * obw * 3.6; } else { flips_dol++; v_dol = wob * obw * 3.6; } ost = h.o.odr; }
            }
            if (flips_gora != 1 || flips_dol != 1) BLAD("ODR: przelaczen w gore %d, w dol %d (ma byc po 1)", flips_gora, flips_dol);
            else if (v_gora <= v_dol + 5) BLAD("ODR: histereza - w gore przy %.0f km/h, w dol przy %.0f km/h", v_gora, v_dol);
            if (v_gora < 50 || v_gora > 70) BLAD("ODR: 400 Hz od %.0f km/h (spodziewane ok. 60: 8 na obrot, odstep < 4)", v_gora);
        }
        // rozgeszczenie po wstrzasie: 20 km/h, po zlej probce odstep ok. polowy i wraca po GEST_T
        sym_t g; sym_init(&g, 0.3, 2);
        double wob3 = 20 / 3.6 / obw;
        uint32_t k = 0;
        for (; k < 256 * 9; k++) sym_krok(&g, k, profil(k / 256.0, wob3), 0);
        uint32_t spok = obroty_odstep(&g.o, k);
        uint32_t min_po = 1000, po_gest = 0;
        // jedna zla probka (wstrzas): odstep po niej < spokojnego
        for (; ; k++) { g.nast = k; if (sym_krok(&g, k, profil(k / 256.0, wob3), 1)) break; }
        min_po = obroty_odstep(&g.o, k);
        if (min_po >= spok) BLAD("rozgeszczenie: po wstrzasie odstep %u, spokojny %u", min_po, spok);
        for (uint32_t k2 = k + 1; k2 < k + 256; k2++) sym_krok(&g, k2, profil(k2 / 256.0, wob3), 0);
        po_gest = obroty_odstep(&g.o, k + 256);
        if (po_gest + 2 < spok || po_gest > spok + 3) BLAD("rozgeszczenie: po 1 s spokoju odstep %u, mial wrocic do ok. %u", po_gest, spok);
    }

    // 4b. stopnie: rowno 8 przy kazdej predkosci, kazdy stopien
    // srednio dokladnie 8 / 12 / 16 / 20 / 24 na obrot, drgania podnosza stopien i spokoj go obniza, wolno nigdy rzadziej niz 16/s
    {
        int na[] = { 8, 12, 16, 20, 24 }, kmh[] = { 20, 40, 60, 80 };
        for (int st = 0; st < 5; st++)
            for (int i = 0; i < 4; i++)
            {
                obroty_t o; obroty_init(&o); o.stan = OBR_RUCH; o.stopien = (uint8_t)st;
                double wob = kmh[i] / 3.6 / 2.105; o.w = (int32_t)(5760 * wob);
                uint32_t suma = 0;                           // ulamek przenoszony tak jak w obroty_probka
                for (int k = 0; k < 2560; k++)
                {
                    uint32_t b = (uint32_t)(256.0 * 256 / wob / na[st]), d = obroty_odstep(&o, 5000);
                    suma += d; o.ul = (uint8_t)(o.ul + b);
                }
                double jest = 2560 / (suma / 256.0 * wob);
                if (fabs(jest - na[st]) > 0.15) BLAD("stopien %d, %d km/h: %.2f na obrot, ma byc %d", st, kmh[i], jest, na[st]);
            }
        for (int i = 0; i < 5; i++)                          // pelna droga przez obroty_probka, rowna nawierzchnia
        {
            int v[] = { 20, 35, 50, 75, 100 }; sym_t s; sym_init(&s, 0.3, 5 + i);
            double wob = v[i] / 3.6 / 2.105, kon = 2 + wob / 1.4 + 4; int n = 0;
            for (uint32_t k = 0; k < (uint32_t)((kon + 8) * 256); k++) { int p = sym_krok(&s, k, profil(k / 256.0, wob), 0); if (k >= (uint32_t)(kon * 256)) n += p; }
            double jest = n / (8 * wob);
            if (fabs(jest - 8) > 0.3) BLAD("rowno %d km/h: %.2f na obrot, ma byc 8", v[i], jest);
        }
        sym_t s; sym_init(&s, 0.3, 9); double wob = 25 / 3.6 / 2.105; uint32_t k = 0; int pop = 0, najw = 0;
        for (; k < 256 * 10; k++) sym_krok(&s, k, profil(k / 256.0, wob), 0);
        if (s.o.stopien) BLAD("stopnie: rowno %d zamiast 0", s.o.stopien);
        int drg[] = { 200, 300, 600, 1200 };                  // coraz gorsza droga: stopien ma rosnac
        for (int i = 0; i < 4; i++)
        {
            s.szum = drg[i]; for (uint32_t e = k + 256 * 8; k < e; k++) sym_krok(&s, k, wob, 0);
            if (s.o.stopien < pop) BLAD("stopnie: szum %d - stopien spadl z %d na %d", drg[i], pop, s.o.stopien);
            pop = s.o.stopien; if (pop > najw) najw = pop;
        }
        if (najw != 4) BLAD("stopnie: przy najgorszej drodze %d zamiast 4", najw);
        s.szum = 60; for (uint32_t e = k + 256 * 5; k < e; k++) sym_krok(&s, k, wob, 0);
        if (s.o.stopien) BLAD("stopnie: po 5 s rownej drogi %d zamiast 0", s.o.stopien);
        for (int st = 0; st < 5; st++)                       // wolno: 16..48 na sekunde, obrot miesci sie w oknie
            for (int w = 0; w < 12000; w += 100)
            {
                obroty_t o; obroty_init(&o); o.stan = OBR_RUCH; o.stopien = (uint8_t)st; o.w = w;
                uint32_t d = obroty_odstep(&o, 5000);
                if (d > 16) BLAD("wolno: stopien %d, w %d: odstep %u (rzadziej niz 16/s)", st, w, d);
                if (d < 16 && w && 256.0 * 5760 / w / d > 60) BLAD("wolno: stopien %d, w %d: %.0f na obrot - obrot nie miesci sie w oknie", st, w, 256.0 * 5760 / w / d);
            }
    }

    // 5. czasy protokolu wlasnego: WL_CO (predkosc najczesciej co 0,25 s), WL_ZYCIE (co 2 s), WL_ILE (zawrocenie dopiero po utrzymaniu)
    {
        obroty_t o; obroty_init(&o); o.stan = OBR_RUCH; uint8_t b[WL_MAX];
        wlasny_t w; wlasny_init(&w); w.pilne = 0; w.okres = 130; w.okres_wysl = 130; w.t_wysl = 1000;
        if (wlasny_wiadomosc(&w, &o, 1000 + WL_ZYCIE - 1, b)) BLAD("WL_ZYCIE: wiadomosc bez zmiany przed 2 s");
        if (wlasny_wiadomosc(&w, &o, 1000 + WL_ZYCIE, b) != 10) BLAD("WL_ZYCIE: brak wiadomosci po 2 s");
        w.okres = 100;                             // zmiana o kilka km/h
        if (wlasny_wiadomosc(&w, &o, 1000 + WL_CO - 1, b)) BLAD("WL_CO: wiadomosc przed %d tyknieciami", WL_CO);
        if (wlasny_wiadomosc(&w, &o, 1000 + WL_CO, b) != 10) BLAD("WL_CO: brak wiadomosci po %d tyknieciach", WL_CO);
        if (WL_CO != OBR_HZ / 4) BLAD("WL_CO nie 0,25 s");
        // WL_ILE: skok predkosci o 25 %; od chwili, gdy chwilowa odbiega o ponad luz, wysylana stoi min. WL_ILE tykniec, potem rusza
        double obw = 2.105, wob0 = 20 / 3.6 / obw, wob1 = wob0 * 1.25;
        sym_t s; sym_init(&s, 0.4, 5);
        uint32_t t_skok = 256 * 10, t_odch = 0, t_ruch = 0;
        for (uint32_t k = 0; k < 256 * 14; k++)
        {
            double wob = k < 256 * 2 ? 0 : k < 256 * 4 ? wob0 * (k / 256.0 - 2) / 2 : k < t_skok ? wob0 : wob1;
            uint32_t oprz = s.w.okres, todch = s.w.t_odch; uint8_t odch = s.w.odch;
            if (!sym_krok(&s, k, wob, 0)) continue;
            // skok okresu o > 8 jednostek naraz przy trwajacej odchylce = zawrocenie po WL_ILE (powrot WL_WRACA: 1/8 odchylki ok. 4 jednostek)
            if (k >= t_skok && !t_ruch && odch && (s.w.okres > oprz + 8 || oprz > s.w.okres + 8)) { t_ruch = k; t_odch = todch; }
        }
        if (!t_odch) BLAD("WL_ILE: skok predkosci nie wywolal odchylki");
        else if (!t_ruch) BLAD("WL_ILE: wysylana predkosc nie ruszyla po skoku");
        else if (t_ruch - t_odch < WL_ILE) BLAD("WL_ILE: predkosc ruszyla po %u tyknieciach od odchylki, ma byc >= %d", t_ruch - t_odch, WL_ILE);
        else if (t_ruch - t_odch > WL_ILE + 3 * OBR_ODSTEP_MAX) BLAD("WL_ILE: predkosc ruszyla dopiero po %u tyknieciach (ma byc ok. %d)", t_ruch - t_odch, WL_ILE);
    }
    // 6. kolo wirtualne: opoznienie za rozpedzajacym sie kolem nie zalezy od odstepu probek (wzmocnienia petli skaluja sie z odstepem)
    {
        double lag[3]; int dts[3] = { 4, 8, 16 };
        for (int id = 0; id < 3; id++)
        {
            sym_t s; sym_init(&s, 0.3, 7); s.szum = 20;
            double sum = 0; int n = 0;
            for (uint32_t k = 0; k < 256 * 5; k++)
            {
                double t = k / 256.0, wob = t < 2 ? 0 : (1.4 * (t - 2) < 3 ? 1.4 * (t - 2) : 3);
                if (sym_krok(&s, k, wob, 0)) s.nast = k + dts[id];
                if (t > 3.2 && t < 4.0 && s.o.stan == OBR_RUCH) { sum += wob * 5760 - s.o.wv / 256.0; n++; }
            }
            lag[id] = n ? sum / n : 1e9;
        }
        for (int id = 0; id < 3; id++)
            if (lag[id] < 100 || fabs(lag[id] - lag[1]) > 0.3 * lag[1])
                BLAD("kolo wirtualne: opoznienie przy odstepie %d tykniec %.0f, przy 8: %.0f (ma byc rowne +-30 %%)", dts[id], lag[id], lag[1]);
    }
    printf(bledy ? "TESTY V31: %d bledow\n" : "TESTY V31 OK\n", bledy);
    return bledy != 0;
}
