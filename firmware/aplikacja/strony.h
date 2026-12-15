// Pomiar BLE CSC ze stanu ruchu kola.
// Logika bez sprzetu - testy na PC w testy/test_strony.c.
#ifndef STRONY_H
#define STRONY_H
#include <stdint.h>
#include "obroty.h"
// Pomiar BLE CSC (0x2A5B): flaga obrotow kola, 32-bit obroty, 16-bit czas 1/1024 s. Zwraca dlugosc (7).
int csc_pomiar(const obroty_t * o, uint8_t b[7]);
#endif
