// Ruch kola - opis w obroty.h.
// czas w tykniecach 1/256 s, odstep probek zmienny (obroty_odstep) - predkosci katowe w 1/16 st. na SEKUNDE
// (w), kola wirtualnego w 1/4096 st. na sekunde (wv); dawne stale "na tykniecie 1/32 s" przeliczone na czas (odstep 8 tykniec).
// Srodek okregu: na piascie do grawitacji dochodzi sila odsrodkowa (stala w ukladzie czujnika, ok. 2 g przy
// 40 km/h), wiec w jezdzie kat liczymy wzgledem srodka okna (max+min)/2 z ostatnich 2 s. Okno widzi pelny
// okrag dopiero po obrocie, a przy ruszaniu odsrodkowej prawie nie ma (kilkadziesiat mg) - wtedy srodek = 0,
// dzieki temu kat jest dobry od pierwszej probki ruchu.
#include "obroty.h"
#ifndef SLAD_WCZ                 // liczniki do prob na PC
#define SLAD_WCZ
#define SLAD_POZ
#define SLAD_DWA
#endif

#define HIST_OBR 64              // 4 st.: obrot zatwierdzony dopiero 4 st. za 360 (szum przy kole stojacym tuz przed 360)
#define MIN_WEKTOR_MG 500        // krotszy wektor wzgledem srodka -> kat niepewny, probka pominieta
#define SPOKOJ 128               // 8 st.: probka "spokojna" przy postoju
#define DRYF 360                 // 22 st.: wolny dryf przy postoju (szum, poruszony rower) zerujemy co 1 s
#define STOP_OKNO (OBR_HZ / 2)   // 0,5 s
#define STOP_KAT 240             // 15 st. w 0,5 s = ponizej ok. 0,5 km/h -> stoi
#define CHW_OKNO (OBR_HZ / 8)    // predkosc chwilowa z ostatniej 1/8 s

static int32_t abs32(int32_t a) { return a < 0 ? -a : a; }

// Wirtualne kolo: petla 2. rzedu (jak PLL) ciagnie gladki kat za zmierzonym. Pasmo 2 rad/s,
// tlumienie krytyczne: K1 = 2 wn T, K2 = (wn T)^2, T = 1/32 s. Przy stalym przyspieszaniu predkosc bez bledu,
// tylko kat o a/wn^2 z tylu (na koncu rozpedzania predkosc ok. 1 s o 5-7 % za duza). Zmiana predkosci na
// tykniecie <= GL_AMAX (bezwladnosc: 1 g na obwodzie 2,1 m = ok. 1680 st./s^2 = 1,64 st. na tykniecie^2 = 6700
// w jednostkach 1/4096 st.).
// odstep probek jest zmienny, wiec wzmocnienia petli sa NA TYKNIECIE 1/256 s (dt = odstep w tykniecach,
// co najwyzej 32): GL_K1 = 2 wn / 256 (wn = 2 rad/s) * 1024 = 16, GL_K2 (zmiana predkosci wirtualnej, jednostki na s) = wn^2 / 256 * 1024 = 16
// - przy odstepie 8 tykniec (dawne 1/32 s) daje dokladnie dawne 128 i 4. wv = predkosc kola wirtualnego w 1/4096 st. NA SEKUNDE.
#ifndef GL_K1
#define GL_K1 16                 // /1024 na tykniecie: 2 * 2 rad/s (3 rad/s skakalo bardziej, 1,5 rad/s za wolno po rozpedzaniu - test)
#endif
#ifndef GL_K2
#define GL_K2 16                 // /1024 na tykniecie^2
#endif
#define GL_AMAX 26800            // 1 g na tykniecie (6700 na dawne tykniecie 1/32 s; bylo 0,6 g - przy ostrym hamowaniu kolo wirtualne nie nadazalo)
#define GL_BRAMKA (60 * 16 * 256) // blad > 60 st. - probka podejrzana (hamowanie 0,6 g daje ok. 110 st. lagu, ale narasta powoli)
#define GL_POL (180 * 16 * 256)
#define GL_SKOK (360 * 16 * 256)  // blad > obrot - kolo wirtualne ustawiane od nowa

// Najkrotszy dozwolony odstep po poprzednim: predkosc moze wzrosnac najwyzej o OGR_A * poprzedni odstep
// (1 g - wiecej rower nie przyspiesza; tylko przeciw zlym danym, zwykle wygladzanie robi kolo wirtualne).
// Obwod przyjety 2,1 m (czujnik go nie zna) - dla innego kola granica przesuwa sie proporcjonalnie.
#define OGR_OBWOD 2105u          // mm
#ifndef OGR_A
#define OGR_A 9800u              // mm/s^2
#endif
static uint32_t odstep_przy(uint32_t p, uint32_t a)
{
    if (!p) return 0;
    uint32_t v = OGR_OBWOD * 1024u / p, dv = a * p / 1024u;   // mm/s
    return OGR_OBWOD * 1024u / (v + dv);
}
static uint32_t min_odstep(const obroty_t * o) { return odstep_przy(o->okres_v, OGR_A); }

// Okno rytmu: przyspieszanie i hamowanie maja
// INNE granice, stale 0,5 g w obie strony bylo tylko punktem wyjscia.
//  - najwczesniejszy obrot: przyspiesza moc nog (ok. 0,25 g przy 20 km/h, 0,12 g przy 40 - maleje jak 1/v) + zjazd
//    ok. 0,1 g; przy ruszaniu najwyzej 0,5 g. Obrot troche za wczesnie jest prawdziwy, tylko zle zmierzona chwila:
//    czas przesuwany na brzeg okna, obrot zostaje.
//  - najpozniejszy: hamowanie do ok. 0,6 g (dalej rower leci przez kierownice). Pozniej, a kolo kreci sie dalej
//    w starym tempie = zgubiony obrot.
//  Ogranicznik 1 g (OGR_A, obrot czeka w dlugu) zostaje jako granica dla danych calkiem niemozliwych.
#ifndef OKNO_WCZ
#define OKNO_WCZ 1
#endif
#ifndef OKNO_POZ
#define OKNO_POZ 1
#endif
static uint32_t okno_min(uint32_t p)
{
    if (!p) return 0;
    uint32_t v = OGR_OBWOD * 1024u / p;                        // mm/s
    uint32_t a = 13600000u / (v ? v : 1) + 980u;               // mm/s^2: moc/(masa*v) + zjazd
    return odstep_przy(p, a > 4900u ? 4900u : a);
}
// 1 = odstep d po odstepie p za dlugi nawet jak na hamowanie 0,6 g (v2^2 = v^2 - 2 a C; nizej ok. 18 km/h kolo moze
// stanac w jednym obrocie, wtedy nic nie wiadomo)
static int okno_za_pozno(uint32_t p, uint32_t d)
{
    if (!p || p >= 4096 || d <= p) return 0;
    uint32_t v = OGR_OBWOD * 1024u / p, u = OGR_OBWOD * 1024u / d;
    return v * v > u * u + 2u * 5900u * OGR_OBWOD;
}

// Czy zdarzenie w chwili tz byloby za szybko po poprzednim.
static int zbyt_wczesnie(const obroty_t * o, uint32_t tz)
{
    // wzgledem prawdziwego czasu poprzedniego obrotu (wysylany moze byc przesuniety przez
    // trzymanie rytmu - wtedy zwykly obrot wygladal na "za wczesnie" i szedl przez dlug w innym tempie)
    return o->okres_v && o->okres_v < 4096 && (int32_t)(tz - (o->t_prawdz + min_odstep(o))) < 0;
}

// trzymanie
// rytmu. Czujnik pamieta wysylany odstep obrotow P i zmienia go dopiero, gdy srednia z 4 ostatnich prawdziwych
// obrotow odejdzie od P o wiecej niz TRZYMAJ_PROC % - licznik pokazuje wtedy te sama liczbe zamiast drgac o szum.
// Czas wysylany moze sie roznic od prawdziwego; roznica oddawana malymi krokami (najwyzej TRZYMAJ_KOR promili
// odstepu na obrot - ponizej progu zmiany liczby na liczniku), twardo nie wiecej niz TRZYMAJ_PROC % odstepu. Obroty zawsze
// wszystkie.
// (Pierwsze proby: trzymanie samego czasu z progiem przesuniecia dawalo w testach skoki odstepu 4-14 %.)
#ifndef TRZYMAJ_PROC
#define TRZYMAJ_PROC 3
#endif
#ifndef TRZYMAJ_KOR
#define TRZYMAJ_KOR 10
#endif
#define TRZYMAJ_N 4
#ifndef TRZYMAJ_TRYB
#define TRZYMAJ_TRYB 2
#endif
#ifndef TRZYMAJ_LIM
#define TRZYMAJ_LIM TRZYMAJ_PROC
#endif
#ifndef TM_DZIEL
#define TM_DZIEL 8               // zmierzony czas obrotu bierzemy, gdy pozniejszy od wirtualnego o > 1/TM_DZIEL odstepu
#endif
static void wyslij_obrot(obroty_t * o, uint32_t tz, int trzymaj)
{
    uint32_t t_sur = tz;          // nastepny obrot mierzymy od prawdziwej chwili, nie od poprawionej (inaczej tez bylby "za wczesnie")
#if OKNO_WCZ
    if (trzymaj && o->okres_v && o->okres_v < 4096 && !o->start)
    {
        int32_t brak = (int32_t)(o->t_prawdz + okno_min(o->okres_v) - tz);
        if (brak > 0 && brak <= (int32_t)(o->okres_v / 4)) { tz += (uint32_t)brak; SLAD_WCZ; }   // krecenie reka bywa szybsze - najwyzej 1/4
    }
#endif
#if OKNO_POZ
    if (trzymaj && !o->start && okno_za_pozno(o->okres_v, tz - o->t_prawdz))
    {
        // potwierdzenie z kata: kolo wirtualne dalej kreci sie w tempie, w ktorym ten odstep to ok. 2 obroty
        uint32_t aw = (uint32_t)abs32(o->wv), pw = aw ? (uint32_t)OBR_PELNY * 256 * 1024u / aw : 0, d = tz - o->t_prawdz;
        SLAD_POZ;
        if (pw && d * 4 > pw * 7 && d * 4 < pw * 9) { o->obroty++; o->t_prawdz += d / 2; o->t_zdarz += d / 2; SLAD_DWA; }
    }
#endif
    uint32_t tp = tz, okres_nowy = 0;
    // tylko zwykly obrot z pomiaru - obrot z dlugu ma czas wyliczony (nie pozniej niz teraz), przesuniecie
    // mogloby wypchnac go w przyszlosc, a nastepny wtedy szedl z odstepem 1/1024 s (test przysp. 8 obr/s)
#if TRZYMAJ_TRYB == 1
    // tryb 1: trzymanie czasu - poprzedni odstep, dopoki prawdziwy czas nie odejdzie o > TRZYMAJ_PROC % odstepu;
    // potem odstep za prawdziwym, przesuniecie oddawane po 1/4 na obrot
    if (trzymaj && TRZYMAJ_PROC && o->okres_v && o->okres_v < 4096 && !o->start)
    {
        int32_t d = (int32_t)(o->t_zdarz + o->okres_v - tp), lim = (int32_t)(o->okres_v * TRZYMAJ_PROC / 100);
        if (abs32(d) <= lim) tz = o->t_zdarz + o->okres_v;
        else tz = tp + (int32_t)(o->t_zdarz - o->t_prawdz) * 3 / 4;
    }
#else
    if (trzymaj && TRZYMAJ_PROC && o->okres_v && o->okres_v < 4096 && !o->start)
    {
        uint32_t P = o->okres_v;
        int n = o->n_pr < TRZYMAJ_N ? o->n_pr : TRZYMAJ_N;
        uint32_t A = n ? (tp - o->t_pr[(o->n_pr - n) & 3]) / (uint32_t)n : tp - o->t_prawdz;
        if (abs32((int32_t)(A - P)) * 100 > (int32_t)(P * TRZYMAJ_PROC)) P = A;   // rytm sie zmienil
        int32_t e = (int32_t)(o->t_zdarz + P - tp);                // przesuniecie, gdyby wyslac rowno P
        int32_t kor = -e / 4, cm = (int32_t)(P * TRZYMAJ_KOR / 1000);
        if (kor > cm) kor = cm; else if (kor < -cm) kor = -cm;
        int32_t off = e + kor, lim = (int32_t)(P * TRZYMAJ_LIM / 100);
        if (off > lim) off = lim; else if (off < -lim) off = -lim;
        tz = tp + (uint32_t)off;
        okres_nowy = P;
    }
#endif
    o->t_prawdz = t_sur; o->t_pr[o->n_pr & 3] = t_sur; o->n_pr = (uint8_t)(o->n_pr < 200 ? o->n_pr + 1 : o->n_pr - 4 + 1);
    if ((int32_t)(tz - o->t_zdarz) <= 0) tz = o->t_zdarz + 1;   // czas nie moze sie cofnac
    // odstep liczony tez dla 1. obrotu po ruszeniu (od chwili ruszenia) - bez tego ogranicznik nie dzialal
    // na 2. obrocie i przy ruszaniu zdarzenia szly parami (test gladzenia,)
    o->okres_v = okres_nowy ? okres_nowy : tz - o->t_zdarz;
    o->t_zdarz = tz;
    o->obroty++;
}

static void wirtualne(obroty_t * o, uint32_t t, int dobra)
{
    uint32_t dt = t - o->t_v;
    if (dt > OBR_HZ) dt = OBR_HZ;
    o->t_v = t;
    o->fv += (int64_t)o->wv * dt / OBR_HZ;
    if (!dobra) return;                                       // zla probka: kolo jedzie dalej z bezwladnosci
    int64_t e = (int64_t)o->kat * 256 - o->fv;
    // Pojedyncza probka daleko od kola wirtualnego to zwykle blad pomiaru (wstrzas: zmierzony kat skoczyl
    // o 80 st. do tylu) - pomijana. Gdy blad trzyma sie 4 probki z rzedu, jest prawdziwy i petla
    // go nadrabia; ponad obrot (dziura w danych) - kat ustawiany od nowa, predkosc zostaje.
    int64_t ae = e < 0 ? -e : e;
    // wyboj 2-3 probki z rzedu (promien ok. 1 g, wiec "dobre") cofal zmierzony kat po
    // kawalku o prawie caly obrot; GL_SKOK ustawial wtedy kolo wirtualne na bledny pomiar - gubiony obrot i podwojny
    // odstep. Gdy dane plyna bez przerwy, a blad to prawie rowno N obrotow, przeskoczyl pomiar (kolo nie zmieni
    // predkosci o obrot w 1/8 s) - pomiar przesuwany o N obrotow, kolo wirtualne zostaje.
    // przeskok pomiaru tylko, gdy zmierzona predkosc zgadza sie z kolem wirtualnym (w granicach 50 %).
    // Przy hamowaniu kolo wirtualne jest o obrot do przodu, a pomiar jest prawdziwy - przesuniecie go o obrot doliczalo obroty
    if (ae > GL_POL && dt <= 2 * OBR_T32 && !o->start && abs32(o->w * 256 - o->wv) < abs32(o->wv) / 2)
    {
        int32_t ek = (int32_t)(e / 256), n = (ek + (ek > 0 ? OBR_PELNY / 2 : -OBR_PELNY / 2)) / OBR_PELNY;
        if (n && abs32(ek - n * OBR_PELNY) < GL_BRAMKA / 256)
        {
            int32_t p = n * OBR_PELNY;
            o->kat -= p; o->kat_dobry -= p;
            for (int k = 0; k < OBR_HIST; k++) o->h_kat[k] -= p;
            o->gl_zle = 0;
            return;
        }
    }
    if (ae > GL_BRAMKA && o->gl_zle < 4) { o->gl_zle++; return; }
    if (ae <= GL_BRAMKA) o->gl_zle = 0;
    if (ae > GL_SKOK)
    {
        o->fv = (int64_t)o->kat * 256;
        // cale obroty z przeskoku od razu do dlugu (wychodza w tempie kola), kat_obr
        // za nimi - wczesniej kand liczyl je po jednym w kolejnych probkach i szly paczka
        if (!o->start)
        {
            int32_t n = (o->kat - o->kat_obr) / OBR_PELNY;
            o->kat_obr += n * OBR_PELNY; o->dlug += (uint8_t)abs32(n); o->kand = 0;   // >8 wychodzi od razu (nizej)
        }
        return;
    }
    int64_t kd = dt < 32 ? (dt ? dt : 1) : 32;                 // wzmocnienia petli rosna z odstepem (stala czasowa petli w sekundach)
    o->fv += e * GL_K1 * kd / 1024;
    int64_t dw = e * GL_K2 * kd / 1024, lim = (int64_t)GL_AMAX * (dt ? dt : 1);
    if (dw > lim) dw = lim; else if (dw < -lim) dw = -lim;
    o->wv += (int32_t)dw;
}

void obroty_init(obroty_t * o)
{
    uint8_t * p = (uint8_t *)o;
    for (unsigned k = 0; k < sizeof *o; k++) p[k] = 0;
}

int obroty_kat(int x, int z)
{
    int ax = x < 0 ? -x : x, az = z < 0 ? -z : z;
    if (ax == 0 && az == 0) return 0;
    int mn = ax < az ? ax : az, mx = ax < az ? az : ax;
    int32_t t = (int32_t)(((int64_t)mn << 15) / mx);                       // 0..32768
    // atan(t) ~ 45 t + 15.64 t (1 - t) stopni (blad < 0.25 stopnia)
    int32_t a = (int32_t)((720 * (int64_t)t + 250 * (int64_t)t * (32768 - t) / 32768) >> 15);  // 1/16 st.
    if (az > ax) a = 1440 - a;                                              // 0..90 st.
    if (x < 0) a = 2880 - a;                                                // 0..180
    if (z < 0) a = 5760 - a;                                                // 0..360
    if (a >= 5760) a -= 5760;
    return (int)a;
}

// Najnowszy wpis historii starszy o co najmniej dt tykniec; -1 gdy historia za krotka.
static int hist_wstecz(const obroty_t * o, uint32_t t, uint32_t dt)
{
    for (int k = 1; k < o->h_n; k++)
    {
        int j = (o->h_i + OBR_HIST - 1 - k) % OBR_HIST;
        if (t - o->h_t[j] >= dt) return j;
    }
    return -1;
}

// Predkosc w fazie startu (od ruszenia do 1. pelnego obrotu): nachylenie prostej przez kat z kolejnych probek
// (najmniejsze kwadraty). 1/5 fali sinusa wystarcza do pewnego wykrycia ruszenia -
// z samych koncow luku blad predkosci dochodzil do 40 %. Nachylenie to predkosc w srodku okna, a rower rusza z miejsca
// (v^2 = 2 a s), wiec do chwili obecnej dochodzi v^2 / 2s na sekunde. Probki tylko po ruszeniu.
#ifndef ST_OKNO
#define ST_OKNO 12              // symulacja ruszania 0,3-3 m/s^2: blad med 3-5 %, 90 % prob do 16 % (przed: 10-15 / 40 %)
#endif
#ifndef ST_POPR
#define ST_POPR 1                // najwyzej 1/8: wiecej poprawia ostre ruszanie, ale zawyza o 25 % kolo krecone od razu stala predkoscia
#endif
static void start_predkosc(obroty_t * o, uint32_t t)
{
    int32_t n = 0; int64_t st = 0, sk = 0, stt = 0, stk = 0;   // tykniecia 1/256 s - sumy kwadratow w 64 bitach
    for (int k = 0; k < o->h_n && n < ST_OKNO; k++)
    {
        int i = (o->h_i + OBR_HIST - 1 - k) % OBR_HIST;
        int32_t dt = (int32_t)(o->h_t[i] - t), dk = abs32(o->h_kat[i] - o->kat_ref);
        if (dt < -OBR_HZ) break;
        // ostatnia spokojna probka tylko, gdy bez niej nie ma z czego liczyc
        if ((int32_t)(o->h_t[i] - o->t_spokoj) <= 0 && n >= 2) break;
        n++; st += dt; sk += dk; stt += (int64_t)dt * dt; stk += (int64_t)dt * dk;
    }
    int64_t m = n * stt - st * st, l = n * stk - st * sk;   // predkosc = l / m (1/16 st. na tykniecie)
    if (m <= 0 || l * OBR_T32 < m) { o->okres_chw = 0; return; }   // ponizej 2 st./s (jak przy 32 Hz: 1/16 st. na dawne tykniecie)
    uint32_t p = (uint32_t)((uint64_t)OBR_PELNY * OBR_T1024 * (uint64_t)m / (uint64_t)l);
    // poprawka na srodek okna: 1 + h v / 2s, h = -st/n, s = sk/n -> h v / 2s = -st l / (2 sk m), najwyzej ST_POPR/8
    uint32_t q = sk > 0 ? (uint32_t)(-st * l * 64 / (2 * sk * m)) : 0;
    if (q > ST_POPR * 8) q = ST_POPR * 8;
    p = p * 64 / (64 + q);
    o->okres_chw = p > 65535 ? 65535 : p;
}

static void chwilowa(obroty_t * o, uint32_t t)
{
    if (o->start) { start_predkosc(o, t); return; }
    int j = hist_wstecz(o, t, CHW_OKNO);
    if (j < 0) j = (o->h_i + OBR_HIST - o->h_n) % OBR_HIST;   // za malo historii - od najstarszej
    int32_t kj = o->h_kat[j];
    uint32_t tj = o->h_t[j];
    int32_t dk = abs32(o->kat - kj);
    uint32_t dt = t - tj;
    uint32_t p = (dk < 16 || dt == 0) ? 0 : (uint32_t)((uint64_t)OBR_PELNY * OBR_T1024 * dt / (uint32_t)dk);
    o->okres_chw = p > 65535 ? 65535 : p;
}

// Srodek okregu metoda Kasy (dopasowanie okregu najmniejszymi kwadratami) do ostatnich dobrych probek.
// srodek z calki po ostatnim pelnym obrocie nie nadazal za sila odsrodkowa (do 1,7 g przy
// 33 km/h), a po zgubieniu obrotu spadal do 0 - kat wahal sie +-30 st. i czujnik "stawal" w pelnej jezdzie.
// Proba na nagraniach z jazdy: rowna jazda 197 -> 247 obrotow (GPS 264), teren 152 -> 178 (GPS 177).
// Liczby calkowite (brak FPU): jednostki 16 mg, odchylenie od sredniej obciete do +-4 g (dalej i tak wstrzas),
// zeby iloczyny sum miescily sie w int64. Srodek bez ograniczenia (przy 50 km/h ok. 4 g).
#define KASA_N OBR_OKNO          // do 1 s wstecz, ale tylko do zebrania pelnego obrotu (jak najswiezszy srodek)
#ifndef KASA_MIN
#define KASA_MIN 8
#endif
static int kasa(const obroty_t * o, int * cx, int * cz, int32_t * r2_mg)
{
    int16_t px[KASA_N], pz[KASA_N];                 // int16 (+-1000) - okno 64 probek, stos tylko 1536 B
    int n = 0;
    int64_t sx = 0, sz = 0;
    int32_t kmin = 0x7fffffff, kmax = -0x7fffffff;
    for (int k = 1; k <= KASA_N && k < o->n; k++)
    {
        int j = (o->i + OBR_OKNO - 1 - k) % OBR_OKNO;
        if (!o->bf[j]) continue;
        int32_t kk = o->h_kat[(o->h_i + OBR_HIST - k) % OBR_HIST];   // kat tej probki (historia idzie rowno z oknem)
        if (kk < kmin) kmin = kk;
        if (kk > kmax) kmax = kk;
        if (n >= KASA_MIN && kmax - kmin >= OBR_PELNY) break;     // pelny obrot zebrany
        int32_t x = o->bx[j] / 16, z = o->bz[j] / 16;
        px[n] = (int16_t)x; pz[n] = (int16_t)z; sx += x; sz += z; n++;
    }
    // Krotki luk (wolna jazda) daje zly srodek - metoda Kasy na luku < 1/3 obrotu jest mocno obciazona
    // (Al-Sharadqah, Chernov 2009); wtedy zostaje srodek przeskalowany albo 0 (przy wolnej jezdzie odsrodkowej brak).
    // wymagany pelny obrot - przy 1/2 obrotu rozrzut okresu do 12 % (testy), na starcie srodek 0 jak dawniej
    if (n < KASA_MIN || kmax - kmin < OBR_PELNY - OBR_PELNY / 16) return 0;
    int64_t mx = sx / n, mz = sz / n, suu = 0, svv = 0, suv = 0, a = 0, b = 0;
    for (int k = 0; k < n; k++)
    {
        int64_t u = px[k] - mx, v = pz[k] - mz;
        u = u > 250 ? 250 : (u < -250 ? -250 : u);
        v = v > 250 ? 250 : (v < -250 ? -250 : v);
        int64_t uu = u * u, vv = v * v;
        suu += uu; svv += vv; suv += u * v;
        a += u * (uu + vv); b += v * (uu + vv);           // a = suuu + suvv, b = svvv + svuu
    }
    int64_t det = suu * svv - suv * suv;
    if (det <= 0) return 0;
    int64_t uc = (a * svv - b * suv) / (2 * det), vc = (b * suu - a * suv) / (2 * det);
    int64_t r2 = uc * uc + vc * vc + (suu + svv) / n;     // promien^2 w jedn. 16 mg
    // okrag 250-1400 mg = grawitacja; inaczej zle dopasowanie. bylo od 600 mg - przy szybkim
    // obrocie akcelerometr (50 Hz) zmniejsza okrag do ok. 400 mg i srodek przestawal sie dopasowywac
    if (r2 < 16 * 16 || r2 > 88 * 88) return 0;
    *cx = (int)((uc + mx) * 16); *cz = (int)((vc + mz) * 16); *r2_mg = (int32_t)(r2 * 256);
    return 1;
}

#define R_MIN 550                // probka dobra: odleglosc od srodka 0,55-1,45 promienia okregu (1 g = 1000); dalej = wstrzas
#define R_MAX 1450
#define W_ZYSK 10                // korekta predkosci katowej: 5/16 odchylki od przewidywania na 1/32 s (filtr alfa-beta); jednostki 1/16 st./s
#define W_MAX_ZM 375              // bezwladnosc: predkosc katowa (1/16 st./s) zmienia sie najwyzej o tyle na tykniecie 1/256 s (1500 na dawne 1/32 s w 1/256 st.)
                                 // (ok. 3 x mocne hamowanie 1 g przy kole 0,335 m) - jeden zly pomiar jej nie zrzuci
#define W_MAX 115200             // 20 obr/s (1/16 st./s); bylo 16 obr/s (46080 w dawnych jednostkach) - 120 km/h na 24" to 17,5 obr/s
// Stopnie gestosci: 8 / 12 / 16 / 20 / 24 odczytow na obrot od sily drgan (o->drg). Progi z nagran jazd
// (mediana): powoli i gladko 30-70, zwykla jazda 115-175, sniezny teren 170, najmocniejsze fragmenty 300-400. Prawdziwego terenu MTB
// jeszcze nie ma w nagraniach - po takiej jezdzie progi sprawdzic. Pojedynczy wstrzas albo blad kata > GEST_D: +2 stopnie na 0,25 s.
#ifndef DRG_PROGI
#define DRG_PROGI 130, 190, 260, 340
#endif
#define DRG_HIST 20
#define DRG_START 150            // ruszanie: stopien 12, dopoki srodek okregu sie nie dopasuje
#define DRG_MAX 600
#ifndef GEST_O
#define GEST_O 2                 // po wstrzasie o 2 stopnie (8 -> 16) na GEST_T
#endif
#ifndef GEST_T
#define GEST_T (OBR_HZ / 4)
#endif
#ifndef GEST_D
#define GEST_D 720               // 45 st. (1/16 st.)
#endif
#define ODR_GORA 3               // odstep <= 3 tykniec (od ok. 85 odczytow/s) -> akcelerometr 400 Hz
#define ODR_DOL 6                // odstep >= 6 tykniec (do ok. 43/s) -> z powrotem 100 Hz (histereza)
#define STOP_MG 300              // postoj: wektor w 0,5 s zmienia sie mniej niz o tyle (mg) w X i w Z

// Postoj tylko, gdy wektor przez 0,5 s prawie sie nie zmienia (sam kat stal w miejscu
// takze w szybkiej jezdzie przy zlym srodku -> falszywy STOP i probki 8/s, z ktorych obrotu juz nie widac).
static int spokojny(const obroty_t * o, uint32_t t)
{
    int mnx = 32767, mxx = -32768, mnz = 32767, mxz = -32768;
    // probki z ostatnich 0,5 s (czas, nie liczba - odstep probek jest zmienny); h_t idzie rowno z oknem
    for (int k = 0; k < OBR_OKNO && k < o->n; k++)
    {
        int j = (o->i + OBR_OKNO - 1 - k) % OBR_OKNO;
        if (t - o->h_t[j] > STOP_OKNO) break;
        if (o->bx[j] < mnx) mnx = o->bx[j];
        if (o->bx[j] > mxx) mxx = o->bx[j];
        if (o->bz[j] < mnz) mnz = o->bz[j];
        if (o->bz[j] > mxz) mxz = o->bz[j];
    }
    return mxx - mnx < STOP_MG && mxz - mnz < STOP_MG;
}

// Kat nie zmienil sie (o wiecej niz SPOKOJ = 8 st. - szum probki do ok. 7 st.) od STAB_OKNO tykniec - co najmniej 2 wczesniejsze probki w tym czasie.
#define STAB_OKNO (OBR_HZ * 3 / 2)
static int kat_stoi(const obroty_t * o, uint32_t t)
{
    int n = 0;
    for (int k = 1; k < o->h_n; k++)
    {
        int j = (o->h_i + OBR_HIST - 1 - k) % OBR_HIST;
        if (t - o->h_t[j] > STAB_OKNO) break;
        if (abs32(o->h_kat[j] - o->kat) > SPOKOJ) return 0;
        n++;
    }
    return n >= 2;
}

// Sila drgan: srednia z ok. 1 s odchylki promienia od okregu grawitacji (mg * 16). Nie zalezy od gestosci odczytow ani od
// predkosci kola, wiec stopien nie napedza sam siebie. odch = |r2 - rr2| / 2 g, zla probka liczy sie jak DRG_MAX.
static void drgania(obroty_t * o, int32_t odch, uint32_t dt)
{
    if (odch > DRG_MAX) odch = DRG_MAX;
    if (dt > OBR_HZ / 8) dt = OBR_HZ / 8;
    o->drg += (odch * 16 - o->drg) * (int32_t)dt / OBR_HZ;
    // Stopien: w gore od progu, w dol dopiero DRG_HIST ponizej (bez migotania)
    static const uint16_t prog[OBR_STOPIEN_MAX] = { DRG_PROGI };
    int32_t d = o->drg / 16;
    while (o->stopien < OBR_STOPIEN_MAX && d >= prog[o->stopien]) o->stopien++;
    while (o->stopien && d < prog[o->stopien - 1] - DRG_HIST) o->stopien--;
}

static int probka_(obroty_t * o, int x, int z, uint32_t t)
{
    int px = o->bx[(o->i + OBR_OKNO - 1) % OBR_OKNO], pz = o->bz[(o->i + OBR_OKNO - 1) % OBR_OKNO];
    o->dmg = (int16_t)(o->n ? abs32(x - px) + abs32(z - pz) : 0);
    // Srodek okregu (tylko w ruchu; na postoju 0 - stary srodek z jazdy dawal falszywy start,).
    int cx = 0, cz = 0;
    if (o->stan == OBR_RUCH)
    {
        int32_t r2f;
        if (kasa(o, &cx, &cz, &r2f))
        {
            o->fcx = (int16_t)cx; o->fcz = (int16_t)cz; o->w_fit = abs32(o->w);
            o->rr2 = o->rr2 ? o->rr2 + (r2f - o->rr2) / 4 : r2f;   // gladko - jedno zle dopasowanie nie przestawia granic
        }
        else if (!o->w_fit && o->od_startu >= 6 * (OBR_NA_OBROT + OBR_NA_STOPIEN * o->stopien) && o->n >= 16 && abs32(o->w) > 128)
        {
            // ruszenie szarpnieciem po postoju - tor kata o obrot za krotki, wiec Kasa (wymaga pelnego obrotu)
            // nigdy sie nie dopasowuje i kat nie wraca (w jednej probie: 15 s bez obrotow). Po 6 obrotach (bardzo wolno: 3 s; liczba probek
            // zalezna od stopnia - stale 48 przy gestych odczytach wypadalo przed pelnym obrotem i przy 2 km/h nie liczylo nic) srodek
            // = srednia 16 ostatnich probek (jak po serii zlych probek ponizej), potem Kasa przejmuje.
            int32_t ax = 0, az = 0;
            for (int k = 0; k < 16; k++) { int j = (o->i + OBR_OKNO - 1 - k) % OBR_OKNO; ax += o->bx[j]; az += o->bz[j]; }
            o->fcx = (int16_t)(ax / 16); o->fcz = (int16_t)(az / 16); o->w_fit = abs32(o->w);
            cx = o->fcx; cz = o->fcz;
        }
        else if (o->w_fit > 128)
        {
            // Za malo dobrych probek (wstrzasy) albo za maly luk okregu: ostatni srodek przeskalowany jak sila
            // odsrodkowa - z kwadratem predkosci katowej (kierunek staly w ukladzie czujnika).
            int64_t q = (int64_t)abs32(o->w) * abs32(o->w), m = (int64_t)o->w_fit * o->w_fit;
            if (q > 4 * m) q = 4 * m;
            cx = (int)(o->fcx * q / m); cz = (int)(o->fcz * q / m);
        }
    }
    o->bx[o->i] = (int16_t)x; o->bz[o->i] = (int16_t)z; o->bf[o->i] = 0;
    int ib = o->i;
    o->i = (uint8_t)((o->i + 1) % OBR_OKNO);
    if (o->n < OBR_OKNO) o->n++;
    o->cx = (int16_t)cx; o->cz = (int16_t)cz;
    int dx = x - cx, dz = z - cz;
    int32_t kat_przed = o->kat, km_przed;
    uint32_t t_przed = o->ma_pop ? o->t_dobry : t;   // czas ostatniej dobrej probki (do interpolacji 360 st.)
    int32_t r2 = (int32_t)dx * dx + (int32_t)dz * dz;
    // Zanim srodek zostal choc raz dopasowany (pierwszy obrot), odsrodkowej nie znamy - szerokie granice,
    // inaczej przy szybkim ruszeniu odpadaly probki pierwszego obrotu (czas 1. obrotu o 4 % za dlugi).
    int32_t rmin2 = 250 * 250, rmax2 = 2000 * 2000;   // bylo 500 - szybkie ruszenie (okrag ok. 450 mg) nie dawalo dobrych probek do 1. dopasowania
    if (o->w_fit)
    {
        // probka dobra: od 0,55 promienia okregu do 1450 mg ( ; tlumienie tylko zmniejsza okrag, wiec gorna
        // granica jak dla 1 g - inaczej jedno za male dopasowanie odrzucalo dobre probki)
        int32_t q = o->rr2 ? o->rr2 : 1000 * 1000;
        rmin2 = (int32_t)((int64_t)q * R_MIN * R_MIN / 1000000); rmax2 = R_MAX * R_MAX;
        // po szybkiej jezdzie rr2 zostaje maly przy hamowaniu - ponizej 2 obr/s okrag i tak ma
        // ok. 1 g, wiec granica nie nizej niz 450 mg (wstrzasy blisko srodka nie przechodza jako dobre)
        if (abs32(o->w) < 11520 && rmin2 < 450 * 450) rmin2 = 450 * 450;
    }
    if (r2 < rmin2 || r2 > rmax2)
    {
        if (o->stan == OBR_RUCH) { o->t_gest = t + GEST_T; drgania(o, DRG_MAX, t - o->t_drg); }   // zla probka (wstrzas) - gesciej
        if (!o->ma_pop) o->t_dobry = t;
        // Wiele zlych probek z rzedu w ruchu: srodek pewnie zly (np. koło w powietrzu, bardzo szybka jazda) -
        // nowy srodek = srednia ostatnich 16 probek (przy kilku obrotach w oknie to dobry srodek), od nowa.
        // liczymy zle w ostatnich 8 (nie tylko z rzedu) - przy 4 probkach na obrot co czwarta wypadala
        // "dobra" i licznik z rzedu sie zerowal, a srodek zostawal 1,2 g obok (test 60 km/h).
        int zl = 0;
        for (int k = 0; k < 8; k++) zl += !o->bf[(o->i + OBR_OKNO - 1 - k) % OBR_OKNO];
        if (o->stan == OBR_RUCH && (++o->zle >= 4 || (zl >= 6 && o->od_startu >= 16)) && o->n >= 16)
        {
            int32_t ax = 0, az = 0;
            for (int k = 0; k < 16; k++) { int j = (o->i + OBR_OKNO - 1 - k) % OBR_OKNO; ax += o->bx[j]; az += o->bz[j]; }
            o->fcx = (int16_t)(ax / 16); o->fcz = (int16_t)(az / 16); o->w_fit = abs32(o->w) > 128 ? abs32(o->w) : 128;
            o->zle = 0;
        }
    }
    else
    {
        int a = obroty_kat(dx, dz);
        o->bf[ib] = 1; o->zle = 0;
        if (o->rr2) drgania(o, abs32(r2 - o->rr2) / 2048, t - o->t_drg);
        if (o->ma_pop)
        {
            // Bezwladnosc kola: kat przewidziany z predkosci katowej, pomiar
            // dopasowany do przewidywania - po wstrzasie (pominiete probki) i przy 4-7 probkach na obrot
            // wiadomo, ile kolo sie obrocilo, zamiast brac najblizszy kat (gubil obroty przy skokach > 180 st.).
            uint32_t dt = t - o->t_dobry;
            if (dt > OBR_HZ / 2) dt = OBR_HZ / 2;
            int32_t pred = (int32_t)(((int64_t)o->w * (int32_t)dt) / OBR_HZ);
            int32_t d = a - o->a_dobry - pred;
            d %= 5760; if (d > 2880) d -= 5760; else if (d < -2880) d += 5760;
            o->kat = o->kat_dobry + pred + d;
            if (o->stan == OBR_RUCH && dt > 0)
            {
                // filtr alfa-beta o stalej czasowej niezaleznej od odstepu - korekta predkosci ~ dt do 1/32 s (stad
                // 10 * min(dt, 8) / dt razy blad kata; przy odstepie 8 = dawne 5/16 bledu predkosci), potem jak dawniej
                int32_t dw = d * W_ZYSK * (dt < OBR_T32 ? (int32_t)dt : OBR_T32) / (int32_t)dt, lim = W_MAX_ZM * (int32_t)dt;
                if (dw > lim) dw = lim; else if (dw < -lim) dw = -lim;
                o->w += dw;
                if (o->w > W_MAX) o->w = W_MAX; else if (o->w < -W_MAX) o->w = -W_MAX;
                // na chwile gesciej, gdy przewidywanie wyraznie sie nie sprawdza
                if (abs32(d) > GEST_D) o->t_gest = t + GEST_T;
            }
        }
        o->kat_dobry = o->kat; o->a_dobry = (int16_t)a; o->t_dobry = t; o->ma_pop = 1;
        o->kat_pop = (int16_t)a;
    }
    o->t_drg = t;
    o->h_kat[o->h_i] = o->kat; o->h_t[o->h_i] = t;
    o->h_i = (uint8_t)((o->h_i + 1) % OBR_HIST);
    if (o->h_n < OBR_HIST) o->h_n++;

    int wynik = 0;
    if (o->stan == OBR_POSTOJ)
    {
        int32_t dk = abs32(o->kat - o->kat_ref);
        if (dk < SPOKOJ) { o->t_spokoj = t; o->kat_spokoj = dk; }
        // pojedyncze uderzenie (kolo szarpniete, wstrzas) nie zaczyna ruchu - pierwsza probka za progiem
        // tylko sie zapamietuje (obroty_szybko podnosi wtedy czestosc), START od drugiej, w te sama strone
        int sg = o->kat < o->kat_ref ? -1 : 1;
        // (druga probka wystarczy od polowy progu: przy odczycie co 0,5 s kolo, ktore zrobilo >180 st., wygladalo na cofniete
        // i druga probka bywala nizej niz pierwsza)
        int rusz = o->zgodne == sg && dk >= OBR_START / 2;
        if (!rusz) o->zgodne = dk >= OBR_START ? (int8_t)sg : 0;
        if (!rusz && o->zgodne) return wynik;
        if (rusz)
        {
            o->zgodne = 0;
            uint32_t t_stop = o->t_zdarz;    // czas STOP, zanim START nadpisze t_zdarz
            // Ruszyl. Czas zdarzenia cofniety do ostatniej spokojnej probki (chwila ruszenia) - liczony od
            // chwili wykrycia dalby pierwszy obrot o ok. 1/3 za szybki .
            o->stan = OBR_RUCH; o->start = 1;
            o->kat_obr = o->kat_ref;
            o->t_ruch = t;
            chwilowa(o, t);
            o->w = o->okres_chw ? (int32_t)((int64_t)OBR_PELNY * 1024 / o->okres_chw) : 0;   // 1/16 st./s
            for (int k = 0; k < OBR_OKNO; k++) o->bf[k] = 0;   // probki postoju nie ida do dopasowania srodka
            o->od_startu = 0;
            o->stopien = 1; o->drg = DRG_START * 16; o->t_gest = t; o->ul = 0;
            if (o->kat < o->kat_ref) o->w = -o->w;
            o->fv = (int64_t)o->kat * 256; o->wv = o->w * 256; o->t_v = t; o->gl_zle = 0;   // kolo wirtualne od zmierzonego
            // ...i jeszcze o kat zrobiony do tej probki (do 8 st., przy 0,5 obr/s to 44 ms), z predkosci chwilowej.
            uint32_t kor = (uint32_t)((uint64_t)o->kat_spokoj * o->okres_chw / OBR_PELNY);
            if (kor > 64) kor = 64;                      // najwyzej 1/16 s
            uint32_t tz = o->t_spokoj * OBR_T1024 - kor;
            // na postoju odczyt co 0,5 s, wiec ostatnia spokojna probka bywa dawno przed ruszeniem.
            // Z miejsca rusza sie najdluzej 2 s / v temu (stale przyspieszenie) - nie wczesniej.
            if (o->okres_chw)
            {
                uint32_t naj = (uint32_t)((uint64_t)2 * (uint32_t)dk * o->okres_chw / OBR_PELNY), zm = t * OBR_T1024 - tz;
                if (zm > naj) tz = t * OBR_T1024 - naj;
            }
            // czas zdarzen nie moze sie cofnac (licznik policzylby 64 s) - najwyzej 1/1024 s po poprzednim
            if ((int32_t)(tz - o->t_zdarz) <= 0) tz = o->t_zdarz + 1;
            o->t_zdarz = tz; o->t_prawdz = tz; o->n_pr = 0;
            // ulamki obrotu sprzed postojow zebraly sie na caly - doliczany tutaj, bo dodany do 1. obrotu dalby
            // licznikowi za duza predkosc (tu dzieli sie przez czas postoju)
            // tylko po postoju dluzszym niz 2 s - po krotkim para (obrot, czas od STOP) dawala skok CSC
            // do 242 km/h (obrot w ulamku sekundy po poprzednim zdarzeniu)
            if (o->reszta >= OBR_PELNY && (int32_t)(tz - t_stop) > 2048) { o->reszta -= OBR_PELNY; o->obroty++; }
            wynik |= OBR_ZM_START;
        }
        else if ((t - o->t_ref >= OBR_HZ && dk < DRYF) || (t - o->t_ref >= STAB_OKNO && dk >= SPOKOJ && kat_stoi(o, t)))
        {
            // drugi warunek - kolo obrocone o 30-60 st. i zostawione (dk > DRYF) trzymalo pelne odczyty
            // az do nastepnego ruchu; teraz po 1,5 s bez zmiany kata nowe odniesienie
            o->kat_ref = o->kat; o->t_ref = t; o->t_spokoj = t; o->kat_spokoj = 0;
        }
        return wynik;
    }

    // RUCH
    if (o->od_startu < 255) o->od_startu++;
    o->t_ruch = t;
    chwilowa(o, t);
    // Obroty liczone z kola wirtualnego: rowne odstepy zdarzen zamiast szumu pojedynczych probek.
    int32_t kv_przed = (int32_t)(o->fv / 256);
    km_przed = kat_przed;
    uint32_t tm_przed = t_przed;
    uint32_t tv_przed = o->t_v;
    wirtualne(o, t, o->bf[ib]);
    int32_t kv = o->kat;
    if (!o->start)
    {
        // 1. obrot po ruszeniu z pomiaru (test: kolo wirtualne startuje z niepewnej predkosci, 1. obrot o 3-7 %
        // za dlugi), potem z kola wirtualnego
        kat_przed = kv_przed; t_przed = tv_przed;   // (zmierzone zostaja w km_przed, tm_przed)
        kv = (int32_t)(o->fv / 256);
    }
    int32_t s = kv - o->kat_obr, as = abs32(s);
    // Kolo wirtualne nie liczy obrotu, ktorego zmierzony kat jeszcze nie zrobil (np. nagle zatrzymanie kola,
    // ktorego bezwladnosc wirtualnego kola nie przewiduje) - obrotow nigdy wiecej niz naprawde.
    int prawdziwy = abs32(o->kat - o->kat_obr) >= OBR_PELNY;
    if (!prawdziwy) o->mprzej = 0;
    else if (!o->mprzej) { o->mprzej = 1; o->t_mprzej = t * OBR_T1024; }   // kiedy zmierzony kat zrobil obrot
    if (as >= OBR_PELNY && !o->kand)
    {
        // Przejscie przez 360 st. miedzy poprzednia a ta probka: interpolacja liniowa (bez niej rozrzut do 8 %
        // przy 40 km/h, bo probka co 1/32 s, a obrot trwa ok. 0,2 s).
        int32_t a1 = abs32(kat_przed - o->kat_obr);
        uint32_t tz = t * OBR_T1024;
        if (as > a1 && a1 < OBR_PELNY)
        {
            uint32_t dt = (t - t_przed) * OBR_T1024;
            tz = t_przed * OBR_T1024 + (uint32_t)((uint64_t)dt * (uint32_t)(OBR_PELNY - a1) / (uint32_t)(as - a1));
        }
        o->kand = 1; o->t_kand = tz;
    }
    if (o->kand && as < OBR_PELNY - HIST_OBR) o->kand = 0;          // cofnal sie (szum, kolo stoi tuz przy 360)
    if (o->kand && as >= OBR_PELNY + HIST_OBR && prawdziwy)
    {
        // Ogranicznik: odstep nie krotszy niz pozwala przyspieszenie
        // 1 g (min_odstep). Gdy kolo wirtualne nadrabia skokiem (zle dane, np. blokujace sie kolo przy
        // ostrym hamowaniu - zdarzenia szly parami co 1/32 s, licznik pokazywal 120-240 km/h), obrot czeka
        // w "dlugu" i wychodzi, gdy minie najkrotszy dozwolony odstep - jak kroki silnika w GRBL.
        // Kolo wirtualne przeszlo 360 st. wczesniej niz zmierzone (ostre hamowanie - wirtualne ma bezwladnosc):
        // czas z chwili, gdy przeszlo zmierzone, inaczej licznik pokazywal predkosc sprzed hamowania az do
        // postoju (37,6 km/h przy prawdziwych 11).
        uint32_t tz_obr = o->t_kand;
        int32_t am = abs32(o->kat - o->kat_obr), am1 = abs32(km_przed - o->kat_obr);
        if (!o->start && am1 < OBR_PELNY && am > am1)
        {
            uint32_t tm = tm_przed * OBR_T1024 + (uint32_t)((uint64_t)(t - tm_przed) * OBR_T1024 * (uint32_t)(OBR_PELNY - am1) / (uint32_t)(am - am1));
            // tylko wyraznie pozniej (> 1/8 odstepu) - drobne roznice to szum pomiaru, ktory kolo wirtualne wygladza
            // (bez tego przy 0,5 obr/s rozrzut okresu 9 %, test)
            if (TM_DZIEL && o->okres_v && (int32_t)(tm - tz_obr) > (int32_t)(o->okres_v / TM_DZIEL)) tz_obr = tm;
        }
        if (!o->start && (o->dlug || zbyt_wczesnie(o, tz_obr))) o->dlug++;
        else { wyslij_obrot(o, tz_obr, 1); wynik |= OBR_ZM_OBROT; }
        o->kat_obr += s > 0 ? OBR_PELNY : -OBR_PELNY;
        o->kand = 0; o->start = 0; o->mprzej = 0;
    }
    uint32_t teraz = t * OBR_T1024;
    if ((int32_t)(teraz - o->t_zdarz) <= 0) teraz = o->t_zdarz + 1;
    if (o->dlug > 8)
    {
        // Za duzo zaleglych (np. wiele zlych danych) - wszystkie jednym zdarzeniem z czasem "teraz" (licznik dostaje
        // ich srednia predkosc). bylo z odstepem 1/1024 s - licznik liczyl tysiace km/h.
        o->okres_v = (teraz - o->t_zdarz) / o->dlug;
        o->obroty += o->dlug; o->dlug = 0; o->t_zdarz = teraz; o->t_prawdz = teraz; o->n_pr = 0;
        wynik |= OBR_ZM_OBROT;
    }
    if (o->dlug && !zbyt_wczesnie(o, t * OBR_T1024))
    {
        // czas wg predkosci kola wirtualnego, nie najkrotszy dozwolony (to byla rampa 1 g, a potem dlugi
        // odstep - skok predkosci w gore i w dol); nie pozniej niz teraz
        uint32_t p = min_odstep(o), aw = (uint32_t)abs32(o->wv);
        uint32_t pw = aw ? (uint32_t)OBR_PELNY * 256 * 1024u / aw : 0;   // 1,5 mld - miesci sie w 32 bitach
        if (pw > p) p = pw;
        uint32_t tz = o->t_zdarz + p;
        if ((int32_t)(tz - teraz) > 0) tz = teraz;
        o->dlug--;
        wyslij_obrot(o, tz, 0);
        wynik |= OBR_ZM_OBROT;
    }
    int j = hist_wstecz(o, t, STOP_OKNO);
    if (j >= 0 && abs32(o->kat - o->h_kat[j]) < STOP_KAT && spokojny(o, t))
    {
        // Stanal. Nowy czas zdarzenia bez obrotu: licznik liczacy d_obr/d_czas od razu pokaze 0
        // ; ostrozny licznik to pominie - nic nie traci.
        // Kolo wirtualne jest troche z tylu (przy hamowaniu do ok. 100 st.) - obrot, ktory zmierzony kat juz
        // zrobil, i dlug liczymy, zeby dystans sie zgadzal . osobnym
        // zdarzeniem z czasem, gdy zmierzony kat przeszedl 360 st., a STOP dopiero 0,5 s pozniej (licznik widzi
        // oba; razem w STOP licznik pokazywal na postoju 9-30 km/h zamiast 0).
        int32_t sr = o->kat - o->kat_obr;
        int ekstra = abs32(sr) >= OBR_PELNY + HIST_OBR;
        if (o->dlug || ekstra)
        {
            uint32_t tz = ekstra && o->mprzej && (int32_t)(o->t_mprzej - o->t_zdarz) > 0 ? o->t_mprzej : teraz;
            o->obroty += o->dlug + (uint32_t)ekstra; o->dlug = 0; o->t_zdarz = tz; o->t_prawdz = tz; o->n_pr = 0;
            if (ekstra) { o->kat_obr += sr > 0 ? OBR_PELNY : -OBR_PELNY; o->mprzej = 0; }
            o->t_odl = t;
            return wynik | OBR_ZM_OBROT;
        }
        if (t - o->t_odl < STOP_OKNO) return wynik;
        int32_t rs = abs32(o->kat - o->kat_obr);                  // niedokonczony obrot nie przepada
        o->reszta += rs < OBR_PELNY ? rs : OBR_PELNY;
        o->stan = OBR_POSTOJ; o->start = 0; o->okres_chw = 0; o->kand = 0; o->zgodne = 0;
        o->t_zdarz = t * OBR_T1024; o->t_prawdz = o->t_zdarz; o->n_pr = 0;
        o->kat_ref = o->kat; o->t_ref = t; o->t_spokoj = t; o->kat_spokoj = 0;
        // Srodek z jazdy juz nie obowiazuje (na postoju 0): czyscimy okno, inaczej przy nastepnym ruchu srodek
        // skakal miedzy 0 a starym i kazdy skok (do ok. 100 st.) wygladal jak ruszenie .
        o->n = 0; o->ma_pop = 0; o->w = 0; o->w_fit = 0; o->zle = 0; o->rr2 = 0;
        o->t_stop = t; o->odr = 0; o->stopien = 0;     // postoj: akcelerometr z powrotem na 100 Hz
        wynik |= OBR_ZM_STOP;
    }
    return wynik;
}

// Odstep w ruchu w 1/256 tykniecia: okres obrotu / (8 + 4 * stopien), z predkosci katowej - wiekszej z zmierzonej i kola
// wirtualnego (przy hamowaniu pierwsza spada szybciej). Od 1 tykniecia (24 na obrot do ok. 80 km/h) do OBR_ODSTEP_MAX * 8 / n.
static uint32_t odstep_ruch(const obroty_t * o, uint32_t st)
{
    uint32_t aw = (uint32_t)abs32(o->w), av = (uint32_t)abs32(o->wv) / 256;
    if (av > aw) aw = av;
    uint32_t n = OBR_NA_OBROT + OBR_NA_STOPIEN * st, naj = OBR_ODSTEP_MAX * 256u * OBR_NA_OBROT / n;
    uint32_t okr = aw ? (uint32_t)OBR_HZ * OBR_PELNY * 256u / aw : 0xFFFFFFFFu, b = okr / n;
    if (b > naj)
    {
        // wolna jazda: najwyzej OBR_NA_OBROT_NAJW na obrot, zeby caly obrot miescil sie w oknie OBR_OKNO probek (bez tego przy 2 km/h
        // srodek okregu nigdy sie nie dopasowal), ale nigdy rzadziej niz 16/s
        b = okr / OBR_NA_OBROT_NAJW;
        if (b < naj) b = naj;
        if (b > OBR_ODSTEP_MAX * 256u) b = OBR_ODSTEP_MAX * 256u;
    }
    return b < 256 ? 256 : b;
}

// Stopien z chwilowym dodatkiem po wstrzasie
static uint32_t stopien_teraz(const obroty_t * o, uint32_t t)
{
    uint32_t st = o->stopien + ((int32_t)(o->t_gest - t) > 0 ? GEST_O : 0u);
    return st < OBR_STOPIEN_MAX ? st : OBR_STOPIEN_MAX;
}

int obroty_probka(obroty_t * o, int x, int z, uint32_t t)
{
    int r = probka_(o, x, z, t);
    if (o->stan == OBR_RUCH)
    {
        o->ul = (uint8_t)(o->ul + o->ul_nast);       // ulamek z poprzedniego odstepu...
        o->ul_nast = (uint8_t)odstep_ruch(o, stopien_teraz(o, t));   // ...i z tego, ktory teraz wyliczy obroty_odstep
        // ODR akcelerometru wg odstepu, z histereza (odczyt co 10 ms przy 100 Hz bylby spozniony). Pojedynczy wstrzas nie wlacza
        // 400 Hz, dluzsze drgania (20-24 na obrot) tak - inaczej odczyty powtarzalyby te sama probke.
        uint32_t b = odstep_ruch(o, o->stopien) / 256;
        if (b <= ODR_GORA) o->odr = 1; else if (b >= ODR_DOL) o->odr = 0;
    }
    return r;
}

// Odstep do nastepnej probki w tykniecach 1/256 s (opis: odstep_ruch, postoj: obroty.h).
uint32_t obroty_odstep(const obroty_t * o, uint32_t t)
{
    if (o->stan == OBR_POSTOJ)
    {
        if (obroty_szybko(o)) return OBR_ODSTEP_RUSZ;
        return t - o->t_stop < OBR_POSTOJ_GESTO ? OBR_ODSTEP_PO_STOPIE : OBR_ODSTEP_POSTOJ;    // roznica czasow - odporna na przewiniecie
    }
    return (o->ul + odstep_ruch(o, stopien_teraz(o, t))) >> 8;
}

int obroty_szybko(const obroty_t * o)
{
    // takze gdy wektor wyraznie sie zmienia - przy 8 probkach/s szybko krecacego sie
    // kola kat nie rosnie (aliasing), a zmiana wektora widac od razu
    return o->stan == OBR_RUCH || abs32(o->kat - o->kat_ref) >= SPOKOJ || o->dmg > 200;
}

int obroty_drgnal(const obroty_t * o, int32_t prog)
{
    return abs32(o->kat - o->kat_ref) >= prog;
}

void obroty_budz(obroty_t * o, uint32_t t)
{
    o->kat_ref = o->kat; o->t_ref = t; o->t_spokoj = t; o->kat_spokoj = 0; o->ma_pop = 0;
    o->stan = OBR_POSTOJ; o->t_ruch = t; o->t_stop = t;
    // po dlugim snie czasy zdarzen z przed godzin - nowy START liczony od teraz; stan startu zerowany
    o->t_zdarz = o->t_prawdz = t * OBR_T1024; o->n_pr = 0; o->start = 0; o->kand = 0; o->dlug = 0; o->zgodne = 0;
}
