// Test pomiaru BLE CSC.
#include <stdio.h>
#include "../strony.h"
int main(void)
{
    obroty_t o; obroty_init(&o);
    uint8_t c[7]; o.obroty = 0x11223344; o.t_zdarz = 0x5566;
    int zle = csc_pomiar(&o, c) != 7 || c[0] != 1 || c[1] != 0x44 || c[2] != 0x33 || c[3] != 0x22 || c[4] != 0x11 || c[5] != 0x66 || c[6] != 0x55;
    printf(zle ? "BLAD: csc\n" : "TESTY STRONY OK\n");
    return zle;
}
