// Wlasny protokol BLE - opis w wlasny.h i docs/PROTOKOL_BLE.md.
#include "wlasny.h"

// Predkosc chwilowa = czas OSTATNICH pelnych 360 st. (okno przesuwane co probke), a nie ostatniego skonczonego obrotu -
// nowa wartosc 32 razy na sekunde. Dlaczego pelny obrot: srodek okregu nigdy nie jest idealny i predkosc z kawalka kata
// faluje w kazdym obrocie (proba na nagraniach okno 1/3 s dawalo 50-100 nawrotow liczby na minute, rytm
// obrotow 4). Przy szybkiej jezdzie tyle pelnych obrotow, zeby okno mialo co najmniej WL_OKNO tykniec.
// Wysylana predkosc stoi, dopoki chwilowa nie odejdzie o WL_PROG % przez WL_ILE probek z rzedu:
// liczba na ekranie nie skacze, gdy jazda jest rowna.
// czasy w tykniecach 1/256 s, probki w zmiennym odstepie. Okno WL_OKNO i opoznienie WL_ILE_T byly
// 10 i 6 tykniec po 1/32 s.
static uint32_t rozn(uint32_t a, uint32_t b) { return a > b ? a - b : b - a; }

void wlasny_init(wlasny_t * w)
{
    uint8_t * p = (uint8_t *)w;
    for (unsigned k = 0; k < sizeof *w; k++) p[k] = 0;
    w->pilne = 1;
}

// okres z ostatnich N pelnych obrotow do najnowszej probki; 0 = nie da sie (zla probka, za malo historii)
static uint32_t z_kata(const obroty_t * o)
{
    if (!o->bf[(o->i + OBR_OKNO - 1) % OBR_OKNO]) return 0;    // wstrzas
    int a = (o->h_i + OBR_HIST - 1) % OBR_HIST;
    int32_t k0 = o->h_kat[a], cel = OBR_PELNY, pop = 0;
    uint32_t t0 = o->h_t[a], tp = 0, best = 0;
    for (int k = 1; k < o->h_n; k++)
    {
        int j = (a + OBR_HIST - k) % OBR_HIST;
        int32_t dk = k0 - o->h_kat[j];
        uint32_t dt = t0 - o->h_t[j];
        if (dk < 0) dk = -dk;
        while (dk >= cel && dk > pop)
        {
            // interpolacja miedzy probkami; za krotka historia na cale okno (szybka jazda, gesty odstep) - ostatnie pelne obroty
            best = (tp * OBR_T1024 + (dt - tp) * OBR_T1024 * (uint32_t)(cel - pop) / (uint32_t)(dk - pop)) / (uint32_t)(cel / OBR_PELNY);
            if (dt >= WL_OKNO) return best;
            cel += OBR_PELNY;
        }
        pop = dk; tp = dt;
    }
    if (best) return best;
    // wolno: w historii nie ma calego obrotu - z tego, co jest, jesli co najmniej 1/4 obrotu
    return pop >= OBR_PELNY / 4 && tp >= OBR_HZ / 2 ? (uint32_t)OBR_PELNY * OBR_T1024 * tp / (uint32_t)pop : 0;
}

static void paczka(wlasny_t * w, const obroty_t * o)
{
    uint32_t d = o->obroty - w->obr_wid;
    if (!d) return;
    if (d > 1 || w->wyslij_pacz) w->n_pacz = 0;               // kilka naraz (dlug) albo stara nie wyszla - od nowa, licznik zobaczy luke
    if (w->n_pacz)
    {
        uint32_t od = o->t_zdarz - w->t_pacz;
        w->odst[w->n_pacz - 1] = od > 0xFFFE ? 0xFFFF : (uint16_t)od;
    }
    w->n_pacz++; w->wyslij_pacz = 0;
    w->obr_pacz = o->obroty; w->t_pacz = o->t_zdarz;
    if (w->n_pacz >= WL_PACZKA) w->wyslij_pacz = 1;
}

void wlasny_probka(wlasny_t * w, const obroty_t * o, int zm)
{
    if (zm & OBR_ZM_OBROT) paczka(w, o);
    w->obr_wid = o->obroty;
    if (zm & (OBR_ZM_START | OBR_ZM_STOP)) { w->pilne = 1; w->odch = 0; }
    if ((zm & OBR_ZM_STOP) && w->n_pacz) w->wyslij_pacz = 1;
    if (o->stan != OBR_RUCH) { w->okres = 0; return; }
    if (o->start) { w->okres = o->okres_chw; return; }
    uint32_t f = z_kata(o);
#ifndef WL_BEZ_DZIUR
    // Dziura w drodze (nagranie wstrzas 3,2 g): pomiar kata przeskakuje i czas ostatnich 360 st. wychodzil 2 razy za krotki
    // (licznik: 47 km/h przy 23). Prawdziwe przyspieszenie o ponad 1/3 w jednym obrocie powyzej ok. 10 km/h nie zdarza sie w jezdzie,
    // wiec taki wynik pomijamy - rytm pelnych obrotow (okres_v) i tak pojdzie w gore, gdy rower naprawde przyspiesza.
    if (f && o->okres_v && o->okres_v < WL_DZIURA_T && f * 4 < o->okres_v * 3) f = 0;
#endif
    if (!f && (zm & OBR_ZM_OBROT)) f = o->okres_v;
    if (!w->okres) w->okres = f ? f : o->okres_v ? o->okres_v : o->okres_chw;
    if (!f) return;
    // Luz jak w przekladni: predkosc wysylana idzie za chwilowa w odleglosci WL_PROG %, wiec przy ciaglym rozpedzaniu
    // rosnie rowno, a zeby zawrocila, chwilowa musi przejsc caly luz w druga strone (samo drgniecie nie wystarcza).
    // Przy rownej jezdzie wraca do rytmu pelnych obrotow (ponizej), wiec luz nie zostawia stalego bledu.
    uint32_t luz = w->okres * WL_PROG / 100;
    uint32_t tt = o->h_t[(o->h_i + OBR_HIST - 1) % OBR_HIST];            // czas tej probki
    if (rozn(f, w->okres) > luz)
    {
        if (!w->odch) { w->odch = 1; w->t_odch = tt; }
        if (tt - w->t_odch >= WL_ILE) w->okres = f > w->okres ? f - luz : f + luz;
    }
    else w->odch = 0;
#if WL_WRACA
    if (zm & OBR_ZM_OBROT)
    {
        // dzielenie calkowite ucinalo do zera -
        // roznica < WL_WRACA jednostek (1/1024 s) nigdy nie wracala, a przy 60 km/h to az 6 z 129 (4,6 %). Zaokraglenie w gore.
        int32_t d = (int32_t)(f - w->okres);
        d = d >= 0 ? (d + WL_WRACA - 1) / WL_WRACA : -((-d + WL_WRACA - 1) / WL_WRACA);
        w->okres = (uint32_t)((int32_t)w->okres + d);
    }
#endif
}

int wlasny_wiadomosc(const wlasny_t * w, const obroty_t * o, uint32_t t, uint8_t b[WL_MAX])
{
    uint32_t od = t - w->t_wysl, p = w->okres, q = w->okres_wysl;
    if (p > 65535) p = 65535;
    // zmiana > 0,3 km/h: v = C * 3686 / okres, C = 2,105 m, wiec |p - q| * 25870 > p * q
    int zmiana = p != q && (!p || !q || (uint64_t)rozn(p, q) * 25870u > (uint64_t)p * q);
    if (w->pilne || od >= WL_ZYCIE || (zmiana && od >= WL_CO))
    {
        b[0] = (uint8_t)(0x01 | (o->stan == OBR_RUCH ? 0x10 : 0) | (o->start ? 0x20 : 0));
        b[1] = w->nr;
        b[2] = (uint8_t)p; b[3] = (uint8_t)(p >> 8);
        for (int k = 0; k < 4; k++) b[4 + k] = (uint8_t)(o->obroty >> (8 * k));
        b[8] = (uint8_t)o->t_zdarz; b[9] = (uint8_t)(o->t_zdarz >> 8);
        return 10;
    }
    if (w->wyslij_pacz && w->n_pacz)
    {
        b[0] = 0x02; b[1] = w->n_pacz;
        for (int k = 0; k < 4; k++) b[2 + k] = (uint8_t)(w->obr_pacz >> (8 * k));
        b[6] = (uint8_t)w->t_pacz; b[7] = (uint8_t)(w->t_pacz >> 8);
        for (int k = 0; k < w->n_pacz - 1; k++) { b[8 + 2 * k] = (uint8_t)w->odst[k]; b[9 + 2 * k] = (uint8_t)(w->odst[k] >> 8); }
        return 8 + 2 * (w->n_pacz - 1);
    }
    return 0;
}

void wlasny_wyslana(wlasny_t * w, const uint8_t * b, uint32_t t)
{
    if ((b[0] & 0x0F) == 1) { w->okres_wysl = (uint32_t)(b[2] | b[3] << 8); w->t_wysl = t; w->nr++; w->pilne = 0; }
    else { w->n_pacz = 0; w->wyslij_pacz = 0; }
}
