// Ruch kola z akcelerometru na piascie (os kola = Y, grawitacja kreci sie w X-Z).
// Logika bez sprzetu - testy na PC w testy/test_obroty.c.
//
// zamiast samego liczenia obrotow - zdarzenia dla BLE CSC:
//  - START: po 1/4 obrotu od postoju. Czas zdarzenia = chwila ruszenia (ostatnia spokojna probka), obroty bez
//    zmian ("czas minal, predkosc 0") + predkosc chwilowa z ostatnich probek.
//  - OBROT: pelny obrot liczony od kata ruszenia; czas przejscia przez 360 st. interpolowany miedzy probkami.
//  - STOP: kat stoi przez 0,5 s -> nowy czas zdarzenia BEZ nowego obrotu + stan postoju (bit na stronie 5).
// Czas zdarzenia w 1/1024 s (jednostka BLE CSC). zegar 256 Hz, probki w chwilach wyliczonych przez
// obroty_odstep() (dynamicznie: 8-24 na obrot, na postoju 2-8/s), a nie co tykniecie; wszystkie stale czasu w tykniecach 1/256 s.
#ifndef OBROTY_H
#define OBROTY_H
#include <stdint.h>
#define OBR_HZ 256               // tykniec zegara na sekunde (RTC1)
#define OBR_T1024 (1024 / OBR_HZ) // jednostek 1/1024 s na tykniecie
#define OBR_T32 (OBR_HZ / 32)    // tykniec na dawne tykniecie 1/32 s (stare nagrania maja probki co OBR_T32)
#ifndef OBR_OKNO
#define OBR_OKNO 64              // probek w oknie min/max. bylo 32 (1 s przy 32 Hz); przy 12 probkach na obrot
                                 // i 17 obr/s to 5 obrotow - okno pelnego obrotu dla srodka okregu i predkosci z kata
#endif
#define OBR_HIST OBR_OKNO        // ostatnie katy (okno: czy byl pelny obrot, stop: 0,5 s, chwilowa: 1/8 s)
#define OBR_PELNY 5760           // pelny obrot w 1/16 stopnia
#define OBR_START (OBR_PELNY / 5)// 1/5 obrotu od postoju = ruszyl (filtr szumu i wstrzasow); bylo 1/4

enum { OBR_POSTOJ = 0, OBR_RUCH = 1 };
// bity wyniku obroty_probka
#define OBR_ZM_START 1           // ruszyl: nowy czas bez obrotu
#define OBR_ZM_OBROT 2           // pelny obrot
#define OBR_ZM_STOP  4           // stanal: nowy czas bez obrotu

typedef struct {
    int16_t bx[OBR_OKNO], bz[OBR_OKNO];
    uint8_t i, n;
    int32_t h_kat[OBR_HIST];
    uint32_t h_t[OBR_HIST];
    uint8_t h_i, h_n;
    int32_t kat;                 // narastajacy kat kola (1/16 st.)
    int16_t kat_pop;
    uint8_t ma_pop;
    uint8_t stan;                // OBR_POSTOJ / OBR_RUCH
    uint8_t start;               // 1 = od ruszenia do pierwszego pelnego obrotu
    int32_t kat_ref;             // postoj: kat odniesienia
    uint32_t t_ref, t_spokoj;    // postoj: kiedy ustawiony kat odniesienia, ostatnia spokojna probka (tykniecia)
    int32_t kat_spokoj;          // kat (wzgl. odniesienia) w ostatniej spokojnej probce
    int32_t kat_obr;             // kat na poczatku biezacego obrotu
    uint32_t obroty;             // licznik pelnych obrotow (do ANT+ i CSC)
    uint32_t t_zdarz;            // czas ostatniego zdarzenia, 1/1024 s
    uint32_t okres_chw;          // predkosc chwilowa jako okres obrotu w 1/1024 s (0 = stoi/brak)
    uint32_t t_ruch;             // ostatnia chwila ruchu (tykniecia) - do pelnego snu
    uint8_t kand;                // obrot przekroczyl 360 st., czeka na potwierdzenie (histereza)
    uint32_t t_kand;             // interpolowany czas przejscia przez 360 st. (1/1024 s)
    int16_t cx, cz;              // srodek okregu z ostatniej probki (mg) - podglad na PC
    //
    uint8_t bf[OBR_OKNO];        // 1 = probka dobra (promien od srodka ok. 1 g) - tylko takie ida do dopasowania
    int32_t w;                   // predkosc katowa (1/16 st. na SEKUNDE) - bezwladnosc kola: przewidywanie kata
    int32_t kat_dobry;           // kat i surowy kat ostatniej dobrej probki, jej czas
    int16_t a_dobry;
    uint32_t t_dobry;
    int16_t fcx, fcz;            // srodek z ostatniego udanego dopasowania i predkosc katowa wtedy
    int32_t w_fit;
    uint8_t od_startu;           // probek od ruszenia (do 255)
    uint8_t zle;                 // zle probki z rzedu (po kilku - srodek od nowa ze sredniej)
    // wirtualne kolo - gladki kat, za ktorym
    // ida zdarzenia obrotow (jak generator krokow z profilu predkosci w GRBL), predkosc zmienia sie najwyzej
    // tyle, ile pozwala bezwladnosc roweru.
    int64_t fv;                  // kat wirtualnego kola (1/4096 st.)
    int32_t wv;                  // jego predkosc (1/4096 st. na SEKUNDE;)
    uint32_t t_v;                // tykniecie ostatniej aktualizacji
    uint32_t okres_v;            // ostatni wyslany odstep obrotow (1/1024 s), 0 = brak
    uint8_t dlug;                // obroty policzone, czekajace na wyslanie (ogranicznik odstepow)
    uint8_t gl_zle;              // probki z rzedu z duzym bledem (pominiete)
    int16_t dmg;                 // zmiana wektora wzgledem poprzedniej probki (mg) - ruch widac od razu
    // akcelerometr tlumi szybki obrot (promien okregu 1000 mg przy 1,5 obr/s, 380 mg przy
    // 5,5 obr/s) - promien bierzemy z dopasowania zamiast stalego 1 g
    int32_t rr2;                 // kwadrat promienia okregu z ostatnich dopasowan (mg^2), 0 = nieznany
    // ostatni obrot przed STOP osobnym zdarzeniem z czasem przejscia zmierzonego kata
    uint32_t t_mprzej;           // kiedy zmierzony kat przeszedl 360 st. od kat_obr (1/1024 s)
    uint8_t mprzej;
    uint32_t t_odl;              // tykniecie zdarzenia z ostatnim obrotem - STOP najwczesniej 0,5 s pozniej
    // prawdziwy czas
    // ostatniego obrotu - wysylany moze sie od niego roznic o kilka % odstepu, gdy trzymamy staly rytm
    uint32_t t_prawdz;
    uint32_t t_pr[4];            // prawdziwe czasy ostatnich obrotow (srednia odstepu po zmianie rytmu)
    uint8_t n_pr;
    int32_t reszta;              // suma niedokonczonych obrotow sprzed postojow (1/16 st.)
    // do kiedy gestsze odczyty po wstrzasie i ODR akcelerometru (0 = 100 Hz, 1 = 400 Hz)
    uint32_t t_gest, t_stop;   // t_stop: od kiedy postoj (tykniecia)
    uint8_t odr;
    uint8_t stopien;             // stopien gestosci 0..OBR_STOPIEN_MAX -> 8, 12, 16, 20, 24 odczyty na obrot
    int32_t drg;                 // sila drgan nawierzchni, mg * 16
    uint32_t t_drg;
    uint8_t ul_nast, ul;                  // niewykorzystany ulamek tykniecia (1/256) - srednio dokladna liczba odczytow na obrot
    int8_t zgodne;               // postoj - kierunek 1. probki za progiem ruszenia (START dopiero od 2. zgodnej)
} obroty_t;

void obroty_init(obroty_t * o);
// Jedna probka (mg) w chwili t (tykniecia 256 Hz). Zwraca bity OBR_ZM_*.
int obroty_probka(obroty_t * o, int x, int z, uint32_t t);
// 1 = potrzebne czeste odczyty (ruch albo kat zaczal sie zmieniac); 0 = postoj, wystarczy rzadziej.
int obroty_szybko(const obroty_t * o);
// Kat obrocil sie od postoju o wiecej niz prog (1/16 st.) - budzenie z pelnego snu.
int obroty_drgnal(const obroty_t * o, int32_t prog);
// Po pelnym snie (probki rzadkie): nowy kat odniesienia, czas spokoju = t.
void obroty_budz(obroty_t * o, uint32_t t);
// Kat wektora (x, z) w 1/16 stopnia, 0..5759 (bez liczb zmiennoprzecinkowych - procesor nie ma FPU).
int obroty_kat(int x, int z);
// Za ile tykniec (1/256 s, co najmniej 1) ma byc nastepna probka - czysta funkcja stanu, ta sama w czujniku, testach i symulacji PC.
// Ruch:
// stopnie 8 / 12 / 16 / 20 / 24 na obrot, ta sama liczba przy kazdej predkosci. Stopien wynika z sily drgan z ok. 1 s (o->drg, progi
// DRG_PROGI w obroty.c), pojedynczy wstrzas dodaje dwa na 0,25 s. Wolna jazda: nigdy
// rzadziej niz 16/s (OBR_ODSTEP_MAX), na wyzszych stopniach odpowiednio gesciej (do 48/s). Postoj: OBR_ODSTEP_POSTOJ.
uint32_t obroty_odstep(const obroty_t * o, uint32_t t);
#define OBR_NA_OBROT 8                    // stopien 0 (dobra nawierzchnia)
#define OBR_NA_STOPIEN 4                  // kazdy stopien +4
#define OBR_NA_OBROT_NAJW 48              // wolna jazda: wiecej nie (okno OBR_OKNO musi objac obrot)
#define OBR_STOPIEN_MAX 4                 // 8 + 4 * 4 = 24
#define OBR_ODSTEP_MAX (OBR_HZ / 16)      // w ruchu najrzadziej 16 odczytow/s (stopien 0)
// Postoj: nie czesciej niz co 0,5 s -> 2 odczyty/s (OBR_ODSTEP_POSTOJ). Wyjatek:
// przez pierwsze OBR_POSTOJ_GESTO tykniec po zatrzymaniu 8/s (OBR_ODSTEP_PO_STOPIE) - rower stojacy na swiatlach rusza zwykle zaraz,
// a przy 2/s kolo szarpniete reka zgubilo tor kata. Pierwsza probka wyraznie inna od spoczynkowej (obroty_szybko)
// wlacza 64/s od razu, w kazdym czasie postoju.
#ifndef OBR_ODSTEP_POSTOJ
#define OBR_ODSTEP_POSTOJ (OBR_HZ / 2)
#endif
#ifndef OBR_ODSTEP_PO_STOPIE
#define OBR_ODSTEP_PO_STOPIE (OBR_HZ / 8)
#endif
#ifndef OBR_POSTOJ_GESTO
#define OBR_POSTOJ_GESTO (10u * OBR_HZ)
#endif
#define OBR_ODSTEP_RUSZ (OBR_HZ / 64)     // postoj, ale kat sie ruszyl (do START): 64 odczyty/s
#endif
