// Rozpoznawanie polecen konsoli SPD70W - osobno od sprzetu, zeby dalo sie testowac na PC (testy/).
#ifndef POLECENIA_H
#define POLECENIA_H
#include <stdint.h>
// wlasna dlugosc napisu zamiast strlen z biblioteki (miejsce)
static inline unsigned pol_dl(const char * t) { unsigned n = 0; while (t[n]) n++; return n; }
typedef enum { POL_NIEZNANE, POL_INFO, POL_POMOC, POL_DFU, POL_RESET, POL_POD } pol_rodzaj_t;
typedef struct { pol_rodzaj_t rodzaj; uint32_t arg1; int arg2; } polecenie_t;
// "pod N [PROG]": arg1 = tryb 0-3, arg2 = prog mg (0 = domyslny)
void polecenie_rozpoznaj(const char * tekst, polecenie_t * wynik);
#endif
