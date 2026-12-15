// Podglad dla PC: stan algorytmu i surowe probki akcelerometru przez konsole BLE (NUS).
// Po co: czujnik gubi obroty przy duzych wstrzasach - zeby poprawic algorytm, trzeba zobaczyc, co wtedy mierzy.
// Logika bez sprzetu - testy na PC w testy/test_podglad.c, dekoder na PC: narzedzia/podglad_dekoder.py.
//
// Tryby (polecenie "pod N [PROG]", po rozlaczeniu zawsze 0 - zapomniany tryb nie zjada baterii):
//  0 wylaczony,
//  1 STAN: ramka stanu co 0,25 s (kat, obroty, predkosc chwilowa, srodek okregu, zdarzenia),
//  2 ZDARZENIA: stan + surowe probki tylko wokol waznych chwil: wstrzas (skok miedzy probkami > PROG mg
//    w X/Z albo > PROG/2 w Y - os kola, przy zwyklej jezdzie prawie stala), start i stop. Bufor w RAM
//    trzyma ostatnie 4 s, wysylamy 1 s przed zdarzeniem i 1 s po ostatnim -> przy rownej jezdzie radio
//    nadaje tyle co w trybie 1,
//  3 CIAGLE: stan + wszystkie probki (ok. 11 ramek/s) - do nagrywania przejazdu i symulacji na PC.
//
// Ramki (max 20 bajtow - domyslne MTU; pierwszy bajt >= 0x80, wiec nie myla sie z tekstem konsoli):
//  0xA1 SUROWE: [1] bity 0-1 liczba probek (1-3), bit 2 luka (przed ta ramka zgubiono probki),
//               [2..4] mlodszy bajt tykniecia (32 Hz) kazdej probki, [5..18] 9 wartosci 12-bit
//               (x1 y1 z1 x2 ...; jednostka 8 mg, ze znakiem, kolejno od najmlodszego bitu),
//               [19] bity zdarzen probek: 2 bity na probke (bit 0 wstrzas, bit 1 zdarzenie algorytmu).
//  0xA2 STAN:   [1] bit 0 jedzie, 1 faza startu, 2 obrot czeka na potwierdzenie, 4-6 zdarzenia od poprzedniej
//               ramki (start, obrot, stop), 7 wstrzas od poprzedniej ramki; [2..5] tykniecie (u32),
//               [6..9] kat narastajacy 1/16 st. (i32), [10..13] obroty (u32), [14..15] okres chwilowy 1/1024 s,
//               [16..17] srodek okregu x mg (i16), [18..19] srodek z mg (i16). Wszystko little-endian.
//  zegar 256 Hz, probki w zmiennym odstepie. Bajt [1] ramki STAN ma bit 3 (0x08) = "zegar 256 Hz";
//  bez niego (starsze programy) tykniecie = 1/32 s. W ramce SUROWE mlodszy bajt tykniecia zawija sie co 1 s (256 Hz) albo 8 s (starsze),
//  wiec program dodaje w bajcie [1] bity 3-7 = bity 8-12 tykniecia PIERWSZEJ probki ramki (razem 13 bitow = 32 s); dekoder PC
//  (narzedzia/podglad_dekoder.py) rozwija je wzgledem ramki stanu, a kolejne probki ramki wzgledem poprzedniej.
#ifndef PODGLAD_H
#define PODGLAD_H
#include <stdint.h>
#include "obroty.h"

#define POD_RING   128           // probek w buforze (4 s przy 32 Hz, w jezdzie ok. 0,5-8 s) - ok. 1 kB RAM
#define POD_PRZED  32            // probek przed zdarzeniem (1 s)
#define POD_PO     OBR_HZ        // tykniec po ostatnim zdarzeniu (1 s)
#define POD_STAN_CO (OBR_HZ / 4) // tykniec miedzy ramkami stanu (0,25 s)
#define POD_PROG   2000          // domyslny prog wstrzasu (mg na probke). Przy 60 km/h kat skacze o ok. 90 st.
                                 // na probke, czyli wektor 1 g zmienia sie o 1,4 g - prog musi byc wyzej.
#define POD_RAMKA_MAX 20
#define POD_SUR    0xA1
#define POD_STAN_R 0xA2

enum { POD_WYL = 0, POD_STAN = 1, POD_ZDARZ = 2, POD_CIAGLE = 3 };

typedef struct { int16_t x, y, z; uint16_t t; uint8_t fl; } pod_probka_t;   // x y z w jednostkach 8 mg; t = mlodsze 13 bitow tykniecia

typedef struct {
    uint8_t tryb;
    int16_t prog;
    pod_probka_t r[POD_RING];
    uint16_t nast;               // numer nastepnej zapisywanej probki (liczony bez konca, mod 65536)
    uint16_t wysl;               // numer nastepnej do wyslania
    uint16_t gran;               // wysylamy probki < gran
    uint16_t ile;                // ile probek w buforze (max POD_RING)
    uint8_t aktywne;             // tryb 2: trwa okno zdarzenia
    uint32_t do_t;               // tryb 2: okno trwa do tej chwili (tykniecia)
    int16_t px, py, pz;
    uint8_t ma_pop;
    uint8_t luka;
    uint8_t zm_stan;             // zdarzenia od ostatniej ramki stanu (bity 4-7 bajtu [1])
    uint8_t stan_teraz;          // ramka stanu od razu (po wlaczeniu trybu)
    uint32_t t_stan;             // chwila ostatniej ramki stanu
    uint8_t ost_typ, ost_n;      // ostatnio przygotowana ramka (do podglad_wyslana)
    uint32_t ost_t;
} podglad_t;

void podglad_init(podglad_t * p);
void podglad_tryb(podglad_t * p, uint8_t tryb, int16_t prog);   // prog 0 = domyslny
// Probka w mg (jak do obroty_probka) z chwili t (tykniecia) i bity OBR_ZM_* zwrocone przez obroty_probka.
void podglad_probka(podglad_t * p, int x, int y, int z, uint32_t t, int zm);
// Nastepna ramka do wyslania: dlugosc albo 0. Po udanym wyslaniu wywolac podglad_wyslana
// (gdy radio nie przyjelo - nic, ta sama ramka zostanie przygotowana jeszcze raz).
int podglad_ramka(podglad_t * p, const obroty_t * o, uint32_t t, uint8_t b[POD_RAMKA_MAX]);
void podglad_wyslana(podglad_t * p);
#endif
