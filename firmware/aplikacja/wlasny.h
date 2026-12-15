// Wlasny protokol BLE do licznika (docs/PROTOKOL_BLE.md). Logika bez sprzetu -
// testy na PC w testy/test_wlasny.c.
// Predkosc gotowa z czujnika, najczesciej co 0,25 s, przy stalej predkosci duzo rzadziej;
// czasy pelnych obrotow zbierane i wysylane paczkami.
#ifndef WLASNY_H
#define WLASNY_H
#include <stdint.h>
#include "obroty.h"
#define WL_MAX 20                // najdluzsza wiadomosc (MTU 23)
#define WL_CO (OBR_HZ / 4)       // predkosc najczesciej co 0,25 s
#define WL_ZYCIE (2 * OBR_HZ)    // i co najmniej co 2 s
#define WL_PACZKA 7
// Stale algorytmu predkosci (opis w wlasny.c); w naglowku, zeby testy mogly je sprawdzac. .
#ifndef WL_OKNO
#define WL_OKNO (10 * OBR_T32)
#endif
#ifndef WL_PROG
#define WL_PROG 6
#endif
#ifndef WL_ILE
#define WL_ILE (6 * OBR_T32)
#endif
#define WL_DZIURA_T 760          // 1/1024 s na obrot, ok. 10 km/h: wolniej (ruszanie, popchniecie kola) nic nie pomijamy
#ifndef WL_WRACA
#define WL_WRACA 8
#endif
              // obrotow w paczce
typedef struct {
    uint32_t okres;              // predkosc teraz, jako okres obrotu w 1/1024 s (0 = stoi / brak)
    uint32_t okres_wysl;         // ostatnio wyslana
    uint32_t t_wysl;             // kiedy (tykniecia)
    uint32_t obr_pacz, t_pacz;   // ostatni obrot dopisany do paczki i jego czas
    uint32_t obr_wid;            // licznik obrotow przy ostatniej probce
    uint16_t odst[WL_PACZKA - 1];
    uint8_t n_pacz;              // obrotow w zbieranej paczce
    uint32_t t_odch;             // od kiedy (tykniecia) predkosc z kata odbiega od rytmu
    uint8_t odch;                // 1 = odbiega
    uint8_t nr;
    uint8_t pilne;               // start/stop/nowe polaczenie: wyslac od razu
    uint8_t wyslij_pacz;         // paczka gotowa
} wlasny_t;
void wlasny_init(wlasny_t * w);
// Po kazdej probce (zm = bity z obroty_probka).
void wlasny_probka(wlasny_t * w, const obroty_t * o, int zm);
// Wiadomosc do wyslania teraz: dlugosc (0 = nic). Po udanym wyslaniu zawolac wlasny_wyslana.
int wlasny_wiadomosc(const wlasny_t * w, const obroty_t * o, uint32_t t, uint8_t b[WL_MAX]);
void wlasny_wyslana(wlasny_t * w, const uint8_t * b, uint32_t t);
#endif
