// Pomiar BLE CSC - opis w strony.h. ; strony ANT+ usuniete
#include "strony.h"

int csc_pomiar(const obroty_t * o, uint8_t b[7])
{
    b[0] = 0x01;
    b[1] = (uint8_t)o->obroty; b[2] = (uint8_t)(o->obroty >> 8); b[3] = (uint8_t)(o->obroty >> 16); b[4] = (uint8_t)(o->obroty >> 24);
    b[5] = (uint8_t)o->t_zdarz; b[6] = (uint8_t)(o->t_zdarz >> 8);
    return 7;
}
