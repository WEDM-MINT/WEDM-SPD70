// Czas i budzik czujnika - logika bez sprzetu, sprawdzana na PC (testy/test_harmonogram.c). .
// Dlaczego osobno: przewiniecia licznika RTC1 (24 bity przy 256 Hz = 18 h) i czasu 32-bitowego (194 dni) w main.c nie dalo sie
// przetestowac (porownanie czasow ">" gubilo sie po przewinieciu, budzik w przeszlosci).
#ifndef HARMONOGRAM_H
#define HARMONOGRAM_H
#include <stdint.h>

#define HM_RTC_MASKA 0xFFFFFFu            // RTC1: licznik 24-bitowy

typedef struct { uint32_t gora, ost; } hm_zegar_t;
// Licznik 24-bitowy -> czas 32-bitowy. Wolac najrzadziej co 18 h (budzik jest najwyzej co 5 s).
uint32_t hm_zegar(hm_zegar_t * z, uint32_t licznik24);

// Pozniejszy z dwoch czasow (32 bity, odporne na przewiniecie; roznica nie wieksza niz 2^31).
uint32_t hm_pozniejszy(uint32_t a, uint32_t b);

// Czy czas isc spac: postoj, brak polaczen, brak zmiany stanu BLE i od ostatniego ruchu albo zmiany BLE minelo wiecej niz po tykniec.
int hm_czas_na_sen(int postoj, int polaczen, int ble_zm, uint32_t t, uint32_t t_ruch, uint32_t t_ble, uint32_t po);

// Plan budzika za `za` tykniec (od 1): 1 = przerwanie TICK (CC = COUNTER + 1 mogloby nie wyzwolic zdarzenia), 0 = COMPARE z CC w *cc.
int hm_budzik_plan(uint32_t za, uint32_t licznik24, uint32_t * cc);
// Po zapisie CC: czy budzik mogl juz minac (zostalo < 2 tykniec albo CC za licznikiem) - wtedy przerwanie trzeba wyzwolic programowo.
int hm_budzik_spozniony(uint32_t cc, uint32_t licznik24);
#endif
