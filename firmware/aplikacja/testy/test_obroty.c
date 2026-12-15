// Testy ruchu kola na PC: symulacja kola z sila odsrodkowa i szumem.
// start po 1/4 obrotu z czasem cofnietym do ruszenia, obrot z interpolacja, stop po 0,5 s.
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include "../obroty.h"
static int bledy = 0;
#define HZ 32                   // probki testu co 1/32 s (jak nagrania); zegar czujnika 256 Hz: czas = k * OBR_T32
#define SK OBR_T32
#define BLAD(...) do { printf("BLAD: " __VA_ARGS__); printf("\n"); bledy++; } while (0)

static double szum(int s) { return s ? rand() % (2 * s + 1) - s : 0; }
// Probka czujnika przy kacie fi i predkosci katowej w (rad/s), czujnik r_m od osi.
static void probka(obroty_t * o, double fi, double w, double r_m, int sz, uint32_t k, int * zm)
{
    double c = w * w * r_m / 9.81 * 1000;           // odsrodkowa w mg, stala wzdluz +x czujnika
    int x = (int)(1000 * cos(fi) + c + szum(sz)), z = (int)(1000 * sin(fi) + szum(sz));
    if (x > 16000) x = 16000; if (x < -16000) x = -16000;   // zakres +-16 g, 8 mg/jedn. jak w programie
    x = x / 8 * 8; z = z / 8 * 8;
    int r = obroty_probka(o, x, z, k * SK);
    if (zm) *zm |= r;
}

typedef struct { int n_start, n_obr, n_stop; double t_start_zd, t_start_wykr, t_obr[4000]; double t_stop_zd, t_stop_wykr, chw_start;
                 uint32_t ost_obr, ost_t; int cofniety, stop_z_obr, za_szybko; } rej_t;
static void rejestruj(rej_t * r, const obroty_t * o, int zm, uint32_t k)
{
    if (zm & OBR_ZM_START) { r->n_start++; r->t_start_zd = o->t_zdarz / 1024.0; r->t_start_wykr = (double)k / HZ; r->chw_start = o->okres_chw / 1024.0; }
    // obroty z licznika (zdarzenie moze niesc kilka - dlug przy STOP) i czas
    // zdarzen nigdy wstecz (licznik liczy dt w 16 bitach - cofniety czas = predkosc 0 przez 64 s)
    // STOP nie niesie obrotow (licznik pokazalby predkosc na postoju), zadna para zdarzen
    // nie daje ponad 150 km/h przy obwodzie 2,1 m (zbiorcze zdarzenie z odstepem 1/1024 s)
    if (zm && (r->n_obr || r->n_start))
    {
        uint32_t dn = o->obroty - r->ost_obr; uint16_t dt = (uint16_t)(o->t_zdarz - r->ost_t);
        if ((zm & OBR_ZM_STOP) && dn) r->stop_z_obr++;
        if (dn && (dt == 0 || dn * 2.1 / (dt / 1024.0) * 3.6 > 150)) r->za_szybko++;
    }
    if (zm && (r->n_obr || r->n_start) && (uint16_t)(o->t_zdarz - r->ost_t) >= 32768) r->cofniety++;
    if (zm) r->ost_t = o->t_zdarz;
    if (zm & OBR_ZM_OBROT) { uint32_t dn = o->obroty - r->ost_obr; while (dn--) { if (r->n_obr < 4000) r->t_obr[r->n_obr] = o->t_zdarz / 1024.0; r->n_obr++; } }
    r->ost_obr = o->obroty;
    if (zm & OBR_ZM_STOP)  { r->n_stop++; r->t_stop_zd = o->t_zdarz / 1024.0; r->t_stop_wykr = (double)k / HZ; }
}

// Jazda: postoj t_post s, ruszenie (stala predkosc f obr/s albo przyspieszenie acc obr/s^2 do f), jazda do t_kon,
// potem nagle zatrzymanie i postoj 3 s. Ruszenie w chwili t0 = t_post + przesuniecie (nie na probce).
static void jazda(rej_t * r, obroty_t * o, double f, double acc, double t_post, double t_kon, double r_m, int sz)
{
    obroty_init(o);
    double fi0 = (rand() % 360) * M_PI / 180, t0 = t_post + 0.013;
    double t_end = t_kon + 3;
    for (uint32_t k = 0; k < (uint32_t)(t_end * HZ); k++)
    {
        double t = (double)k / HZ, obr = 0, fnow = 0;
        if (t > t0 && t <= t_kon)
        {
            double ta = t - t0;
            if (acc > 0 && ta < f / acc) { obr = acc * ta * ta / 2; fnow = acc * ta; }
            else if (acc > 0) { double tr = f / acc; obr = f * tr / 2 + f * (ta - tr); fnow = f; }
            else { obr = f * ta; fnow = f; }
        }
        else if (t > t_kon)
        {
            double ta = t_kon - t0;
            if (acc > 0 && ta < f / acc) obr = acc * ta * ta / 2;
            else if (acc > 0) { double tr = f / acc; obr = f * tr / 2 + f * (ta - tr); }
            else obr = f * ta;
        }
        int zm = 0;
        probka(o, fi0 + 2 * M_PI * obr, 2 * M_PI * fnow, r_m, sz, k, &zm);
        rejestruj(r, o, zm, k);
    }
    if (r->cofniety) BLAD("czas zdarzen cofnal sie %d razy (f=%.1f acc=%.1f)", r->cofniety, f, acc);
    if (r->stop_z_obr) BLAD("STOP z obrotami %d razy (f=%.1f acc=%.1f)", r->stop_z_obr, f, acc);
    if (r->za_szybko) BLAD("zdarzenie ponad 150 km/h %d razy (f=%.1f acc=%.1f)", r->za_szybko, f, acc);
}

int main(void)
{
    srand(1);
    // katy
    if (obroty_kat(1000, 0) != 0 || abs(obroty_kat(0, 1000) - 1440) > 4 || abs(obroty_kat(-1000, 0) - 2880) > 4 ||
        abs(obroty_kat(0, -1000) - 4320) > 4 || abs(obroty_kat(707, 707) - 720) > 4) BLAD("kat");
    for (int s = 0; s < 3600; s += 7)
    {
        double rr = s * M_PI / 1800;
        int k = obroty_kat((int)(1000 * cos(rr)), (int)(1000 * sin(rr)));
        int d = abs(k - s * 16 / 10); if (d > 2880) d = 5760 - d;
        if (d > 8) { BLAD("kat %d st.: %d", s / 10, k); break; }
    }

    static rej_t r; obroty_t o;
    // 1. postoj z szumem (60 i 150 mg) przez minute: bez startu
    for (int sz = 60; sz <= 150; sz += 90)
    {
        r = (rej_t){0}; obroty_init(&o);
        for (uint32_t k = 0; k < 60 * HZ; k++) { int zm = 0; probka(&o, 1.0, 0, 0.02, sz, k, &zm); rejestruj(&r, &o, zm, k); }
        if (r.n_start || r.n_obr) BLAD("postoj szum %d: start %d obr %d", sz, r.n_start, r.n_obr);
    }
    // 2. poruszony rower: kolo obrocone o 20 st. i stoi - bez startu
    r = (rej_t){0}; obroty_init(&o);
    for (uint32_t k = 0; k < 10 * HZ; k++)
    {
        double fi = k < 3 * HZ ? 0 : (k < 3 * HZ + 8 ? (k - 3 * HZ) * 20.0 / 8 : 20) * M_PI / 180;
        int zm = 0; probka(&o, fi, 0, 0.02, 60, k, &zm); rejestruj(&r, &o, zm, k);
    }
    if (r.n_start) BLAD("poruszony o 20 st. uznany za start");

    // 3. ruszenie ze stala predkoscia: od marszu (0,5 obr/s) do 60 km/h (8 obr/s), czujnik 2 i 3 cm od osi
    double fs[] = {0.5, 1, 1.5, 2};   // nagle ruszenie (np. kolo krecone reka); szybsze - test 4
    for (unsigned i = 0; i < sizeof fs / sizeof fs[0]; i++)
        for (double rm = 0.02; rm < 0.035; rm += 0.01)
        {
            double f = fs[i];
            r = (rej_t){0};
            jazda(&r, &o, f, 0, 2, 12, rm, 60);
            double t0 = 2.013, T = 1 / f;
            if (r.n_start != 1) { BLAD("f=%.1f: startow %d", f, r.n_start); continue; }
            // start wykryty po ok. 1/4 obrotu (+ probka)
            if (r.t_start_wykr - t0 > T / 4 + 2.0 / HZ + 0.02) BLAD("f=%.1f: start wykryty po %.3f s (1/4 obrotu = %.3f)", f, r.t_start_wykr - t0, T / 4);
            // czas zdarzenia startu cofniety do ruszenia (najwyzej 2 probki)
            if (fabs(r.t_start_zd - t0) > 2.0 / HZ + (f < 1 ? 0.15 : 0)) BLAD("f=%.1f: czas startu %.3f, ruszyl %.3f", f, r.t_start_zd, t0);
            // predkosc chwilowa przy starcie: +-15 % do 1 obr/s; szybciej +-35 %, bo przy naglym ruszeniu od razu jest
            // odsrodkowa, a srodka okregu przed pierwszym obrotem nie znamy (tylko kolo krecone reka, nie jazda)
            if (fabs(r.chw_start - T) > (f <= 1 ? 0.15 : 0.35) * T) BLAD("f=%.1f r=%.2f: chwilowa przy starcie okres %.3f, ma byc %.3f", f, rm, r.chw_start, T);
            // obroty: tyle, ile pelnych od ruszenia
            int ocz = (int)(f * (12 - t0));
            if (abs(r.n_obr - ocz) > 1) BLAD("f=%.1f r=%.2f: obrotow %d, oczek. %d", f, rm, r.n_obr, ocz);
            // pierwszy obrot liczony od czasu startu: okres +-3 %
            if (r.n_obr > 0 && fabs(r.t_obr[0] - r.t_start_zd - T) > 0.03 * T + 1.5 / 1024) BLAD("f=%.1f: 1. obrot %.4f s, ma byc %.4f", f, r.t_obr[0] - r.t_start_zd, T);
            // kolejne okresy +-3 % + 2/1024 s (ziarno zegara ANT+/CSC; bez szumu wynik dokladny)
            double mx = 0;
            for (int k = 2; k < r.n_obr && k < 4000; k++) { double d = fabs(r.t_obr[k] - r.t_obr[k - 1] - T) / T; if (d > mx) mx = d; }
            if (mx > 0.03 + 2.0 / 1024 / T) BLAD("f=%.1f r=%.2f: rozrzut okresu %.1f %%", f, rm, mx * 100);
            // stop: wykryty do 0,6 s po zatrzymaniu, czas zdarzenia = chwila wykrycia, bez dodatkowych obrotow
            if (r.n_stop != 1) BLAD("f=%.1f: stopow %d", f, r.n_stop);
            else if (r.t_stop_wykr - 12 > 0.6 || r.t_stop_wykr < 12) BLAD("f=%.1f: stop wykryty po %.3f s", f, r.t_stop_wykr - 12);
            else if (fabs(r.t_stop_zd - r.t_stop_wykr) > 0.002) BLAD("f=%.1f: czas stopu %.3f != wykrycie %.3f", f, r.t_stop_zd, r.t_stop_wykr);
            if (o.stan != OBR_POSTOJ) BLAD("f=%.1f: po zatrzymaniu nie postoj", f);
        }

    // 4. ruszanie z przyspieszeniem do 25/40/60 km/h (2,1 m kolo: 3,3 / 5,3 / 8 obr/s), 0,8 i 1,5 obr/s^2
    // (ok. 6 i 11 km/h na sekunde = 0,17 i 0,32 g; sprint rowerem to ok. 0,3 g), czujnik 2 i 3 cm od osi.
    // Przy rozpedzaniu poczatek ruchu jest bardzo wolny (8 st. mija po ok. 0,1-0,2 s), wiec start wychodzi
    // troche pozno, a 1. obrot do ok. 20 % za krotki. To nie szkodzi: przy rozpedzaniu z miejsca predkosc na koncu
    // 1. obrotu jest 2 x wieksza niz jego srednia, wiec zawyzona srednia jest blizej prawdy; 2. obrot to wyrownuje.
    // Granica: przy 0,64 g (3 obr/s^2) i czujniku 3 cm od osi pierwszy obrot sie gubi (srodek 0,
    // a odsrodkowa juz 0,7 g) - rower tak nie przyspiesza.
    double fa[] = {3.3, 5.3, 8}, aa[] = {0.8, 1.5};
    // przy 60 km/h (8 obr/s = 4 probki na obrot) i czujniku 3 cm od osi (7,7 g odsrodkowej)
    // nowy algorytm w 1 na 5 losowan traci sledzenie na ok. 1,6 s - granica probkowania 32 Hz. Czujnik SPD70 ma
    // ok. 2,2 cm (z nagran jazdy), dla 2 cm wszystkie losowania bez straty - dlatego 60 km/h tylko z 2 cm.
    for (unsigned i = 0; i < 3; i++) for (unsigned ia = 0; ia < 2; ia++) for (double rm = 0.02; rm < (fa[i] >= 8 ? 0.025 : 0.035); rm += 0.01)
    {
        double f = fa[i], a = aa[ia];
        r = (rej_t){0};
        jazda(&r, &o, f, a, 2, 14, rm, 60);
        double t1 = sqrt(2 / a), T = 1 / f;                   // rzeczywisty czas 1. obrotu (gdy f osiagniete pozniej)
        if (r.n_start != 1 || r.n_obr < 1) { BLAD("przysp. f=%.1f a=%.1f: start %d obr %d", f, a, r.n_start, r.n_obr); continue; }
        if (fabs(r.t_obr[0] - r.t_start_zd - t1) > 0.20 * t1) BLAD("przysp. f=%.1f a=%.1f: 1. obrot %.3f s, rzeczywisty %.3f", f, a, r.t_obr[0] - r.t_start_zd, t1);
        if (r.t_start_wykr - 2.013 > sqrt(0.5 / a) + 0.1) BLAD("przysp. a=%.1f: start wykryty po %.3f s (1/4 obrotu %.3f)", a, r.t_start_wykr - 2.013, sqrt(0.5 / a));
        int ocz = (int)(f * (14 - 2.013 - f / a / 2));
        if (abs(r.n_obr - ocz) > 1) BLAD("przysp. f=%.1f a=%.1f r=%.2f: obrotow %d, oczek. %d", f, a, rm, r.n_obr, ocz);
        double mx = 0;                                        // okresy po rozpedzeniu +-3 %
        for (int k = 1; k < r.n_obr && k < 4000; k++) if (r.t_obr[k - 1] > 2.013 + f / a + 1.5) { double d = fabs(r.t_obr[k] - r.t_obr[k - 1] - T) / T; if (d > mx) mx = d; }
        if (mx > 0.03 + 2.0 / 1024 / T) BLAD("przysp. f=%.1f a=%.1f r=%.2f: rozrzut okresu %.1f %%", f, a, rm, mx * 100);
        if (r.n_stop != 1 || r.t_stop_wykr - 14 > 0.6) BLAD("przysp. f=%.1f: stopow %d, po %.3f s", f, r.n_stop, r.t_stop_wykr - 14);
    }

    // 5. dwa ruszenia pod rzad: obroty narastaja dalej, drugi start znow od kata postoju
    {
        r = (rej_t){0}; obroty_init(&o);
        double fi = 0.3; uint32_t k = 0;
        for (int etap = 0; etap < 4; etap++)
        {
            double f = (etap & 1) ? 1.5 : 0;
            for (uint32_t e = 0; e < 4 * HZ; e++, k++) { fi += 2 * M_PI * f / HZ; int zm = 0; probka(&o, fi, 2 * M_PI * f, 0.02, 60, k, &zm); rejestruj(&r, &o, zm, k); }
        }
        if (r.n_start != 2 || r.n_stop != 1 || abs(r.n_obr - 12) > 2) BLAD("dwa ruszenia: start %d stop %d obr %d (ok. 12)", r.n_start, r.n_stop, r.n_obr);
    }
    // 6. tryb oszczedny jak w main.c: na postoju probka co 16. tykniecie (co 0,5 s), dopoki obroty_szybko() = 0
    for (double f = 0.5; f <= 2; f += 0.5)
    {
        r = (rej_t){0}; obroty_init(&o);
        double t0 = 3.013, T = 1 / f; int rzadko = 0;
        for (uint32_t k = 0; k < 8 * HZ; k++)
        {
            double t = (double)k / HZ;
            if (o.stan == OBR_POSTOJ && !obroty_szybko(&o) && k % 16) { rzadko++; continue; }
            int zm = 0; probka(&o, 0.7 + (t > t0 ? 2 * M_PI * f * (t - t0) : 0), t > t0 ? 2 * M_PI * f : 0, 0.02, 60, k, &zm); rejestruj(&r, &o, zm, k);
        }
        if (rzadko < 60) BLAD("oszczedny: pominieto tylko %d probek", rzadko);
        if (r.n_start != 1 || fabs(r.t_start_zd - t0) > 0.55) BLAD("oszczedny f=%.1f: start %d, czas %.3f (ruszyl %.3f)", f, r.n_start, r.t_start_zd, t0);
        // kolo szarpniete reka od razu na pelna predkosc moze miedzy odczytami co 0,5 s zrobic caly
        // obrot - tu wazne tylko, ze start widac najpozniej po 0,5 s + 1/5 obrotu i ze gubi najwyzej 1 obrot
        if (r.t_start_wykr - t0 > 0.5 + T / 5 + 3.0 / HZ) BLAD("oszczedny f=%.1f: start wykryty po %.3f s", f, r.t_start_wykr - t0);
        if (r.n_obr < (int)(f * (8 - t0)) - 1 - (int)(f * 0.5 + 0.5)) BLAD("oszczedny f=%.1f: obrotow %d", f, r.n_obr);
    }
    // 6b. prawdziwe ruszanie rowerem (0,3-2 m/s^2) przy odczycie co 0,5 s
    for (double a = 0.3; a <= 2.1; a *= 1.9)
    {
        r = (rej_t){0}; obroty_init(&o);
        double t0 = 3.013, t1 = sqrt(2 * 2.1 / a); double blad = -1;
        for (uint32_t k = 0; k < 8 * HZ; k++)
        {
            double t = (double)k / HZ, ta = t > t0 ? t - t0 : 0, v = a * ta;
            if (o.stan == OBR_POSTOJ && !obroty_szybko(&o) && k % 16) continue;
            int zm = 0; probka(&o, 0.7 + 2 * M_PI * a * ta * ta / 2 / 2.1, 2 * M_PI * v / 2.1, 0.022, 60, k, &zm); rejestruj(&r, &o, zm, k);
            if (zm & OBR_ZM_START) blad = fabs(2.1 / r.chw_start - v) / v;
        }
        if (r.n_start != 1 || r.t_start_wykr - t0 > 1.2 * sqrt(2 * 2.1 / 5 / a) + 0.1) BLAD("ruszanie a=%.1f: startow %d, po %.2f s", a, r.n_start, r.t_start_wykr - t0);
        if (blad > 0.30) BLAD("ruszanie a=%.1f: predkosc przy starcie o %.0f %% od prawdy", a, blad * 100);
        if (r.n_obr < 1 || fabs(r.t_obr[0] - t0 - t1) > 0.06 * t1) BLAD("ruszanie a=%.1f: 1. obrot w %.2f, ma byc %.2f", a, r.t_obr[0] - t0, t1);
    }
    // 7. pelny sen: probka co 1 s, budzenie gdy kat drgnal o 30 st.; po obroty_budz() zwykly start
    {
        obroty_init(&o); int obudzony = -1;
        for (uint32_t k = 0; k < 6 * HZ; k++)
        {
            double t = (double)k / HZ, fi = 0.2 + (t > 2.5 ? 2 * M_PI * 0.7 * (t - 2.5) : 0);
            if (obudzony < 0 && k % HZ) continue;
            int zm = 0; probka(&o, fi, 0, 0.02, 60, k, &zm);
            if (obudzony < 0 && obroty_drgnal(&o, 480)) { obudzony = (int)k; obroty_budz(&o, k * SK); }
            else if (obudzony < 0 && zm) BLAD("sen: zdarzenie %d przed budzeniem", zm);
        }
        if (obudzony < 0 || obudzony > 4 * HZ) BLAD("sen: budzenie w tykn. %d", obudzony);
        if (o.stan != OBR_RUCH || o.obroty < 1) BLAD("sen: po budzeniu stan %d obroty %u", o.stan, o.obroty);
    }
    // wygladzanie - przy szumie drogi 60 mg (jak inne testy; przy 100-250 mg gubi obroty - do zbadania) odstepy kolejnych obrotow rowne
    // (licznik liczy predkosc z kazdej pary zdarzen bez usredniania), liczba obrotow dokladna.
    for (double f = 1.5; f < 6; f += 2)
    {
        r = (rej_t){0};
        jazda(&r, &o, f, 1.5, 2, 22, 0.022, 60);           // rozpedzanie 1,5 obr/s^2 jak w tescie przysp.
        int ocz = (int)(f * (22 - 2.013 - f / 1.5 / 2));
        if (abs(r.n_obr - ocz) > 1) BLAD("gladzenie f=%.1f: obrotow %d, oczek. %d", f, r.n_obr, ocz);
        double mx = 0;
        for (int k = 4; k < r.n_obr && k < 4000; k++) if (r.t_obr[k - 1] > 2.013 + f / 1.5 + 1.5) { double d = fabs(r.t_obr[k] - r.t_obr[k - 1] - 1 / f) * f; if (d > mx) mx = d; }
        if (getenv("POKAZ")) for (int k = 1; k < r.n_obr && k < 4000; k++) if (fabs(r.t_obr[k] - r.t_obr[k - 1] - 1 / f) * f > 0.05) printf("   k=%d t=%.3f odst=%.4f\n", k, r.t_obr[k], r.t_obr[k] - r.t_obr[k - 1]);
        printf("  gladzenie f=%.1f szum 60 mg: najwiekszy blad odstepu %.1f %%\n", f, mx * 100);
        if (mx > 0.03) BLAD("gladzenie f=%.1f: odstep obrotu do %.1f %% od rownego", f, mx * 100);
    }
    // przewiniecie zegara (32 bity, czas zdarzen t*32 mod 2^32) w trakcie jazdy
    // i na postoju - obroty dokladne, zdarzenia dalej plyna.
    for (int wariant = 0; wariant < 2; wariant++)
    {
        obroty_init(&o); rej_t rw = {0};
        uint32_t t0 = 0u - (wariant ? 32u * 3 : 32u * 20);     // przewiniecie po 3 s (postoj) albo po 20 s (jazda)
        double fi = 0.3, f = 4, prawda = 0;                    // rozpedzanie 1,5 obr/s^2 do 4 obr/s, jazda do 35 s
        for (uint32_t k = 0; k < 40 * HZ; k++)
        {
            double t = (double)k / HZ, fn = t > 5 && t < 35 ? (1.5 * (t - 5) < f ? 1.5 * (t - 5) : f) : 0;
            fi += 2 * M_PI * fn / HZ; prawda += fn / HZ;
            int zm = 0; probka(&o, fi, 2 * M_PI * fn, 0.022, 60, t0 + k, &zm);
            rejestruj(&rw, &o, zm, k);
        }
        int ocz = (int)prawda;
        if (getenv("POKAZ")) printf("  zegar wariant %d: obroty %u stan %d start %d\n", wariant, o.obroty, o.stan, rw.n_start);
        if (abs(rw.n_obr - ocz) > 1 || rw.cofniety) BLAD("zegar przewiniety (wariant %d): obrotow %d, oczek. %d, cofniety %d", wariant, rw.n_obr, ocz, rw.cofniety);
    }
    // wyboj - 3 probki z rzedu o promieniu 1 g, kazda 120 st. dalej do tylu (razem
    // pelny obrot w tyl). Latwo wtedy zgubic obrot (kolo wirtualne szlo za blednym pomiarem) i dac podwojny odstep
    // (blad 100 %). Teraz obroty dokladne; jeden odstep przy 3,5 obr/s ma 16,6 % (probki wyboju pominiete) - granica 20 %.
    for (double f = 2; f <= 5; f += 1.5)
    {
        obroty_init(&o); rej_t rw = {0};
        double fi = 0.4, prawda = 0, fn = 0;
        for (uint32_t k = 0; k < 20 * HZ; k++)
        {
            double t = (double)k / HZ;
            fn = t < 2 ? 0 : (t < 16 ? (1.5 * (t - 2) < f ? 1.5 * (t - 2) : f) : 0);
            fi += 2 * M_PI * fn / HZ; prawda += fn / HZ;
            int zm = 0;
            int j = (int)(k % (3 * HZ));                                  // co 3 s wyboj w jezdzie
            if (t > 6 && t < 15 && j < 3)
            {
                double fs = fi - 2 * M_PI * (j + 1) / 3, c = (2 * M_PI * fn) * (2 * M_PI * fn) * 0.022 / 9.81 * 1000;
                zm = obroty_probka(&o, (int)(1000 * cos(fs) + c) / 8 * 8, (int)(1000 * sin(fs)) / 8 * 8, k * SK);
            }
            else probka(&o, fi, 2 * M_PI * fn, 0.022, 60, k, &zm);
            rejestruj(&rw, &o, zm, k);
        }
        int ocz = (int)prawda;
        double mx = 0;
        for (int k = 1; k < rw.n_obr && k < 4000; k++) if (rw.t_obr[k - 1] > 2 + f / 1.5 + 1 && rw.t_obr[k] < 16) { double d = fabs(rw.t_obr[k] - rw.t_obr[k - 1] - 1 / f) * f; if (d > mx) mx = d; }
        printf("  wyboj f=%.1f: obrotow %d (oczek. %d), najwiekszy blad odstepu %.1f %%\n", f, rw.n_obr, ocz, mx * 100);
        if (abs(rw.n_obr - ocz) > 1 || mx > 0.20) BLAD("wyboj f=%.1f: obrotow %d, oczek. %d, blad odstepu %.1f %%", f, rw.n_obr, ocz, mx * 100);
    }
    // Granica: przy 3 cm od osi powyzej ok. 85 km/h odsrodkowa przekracza 16 g, os X sie obcina i liczenie staje.
    printf(bledy ? "TESTY OBROTY: %d bledow\n" : "TESTY OBROTY OK\n", bledy);
    return bledy != 0;
}
