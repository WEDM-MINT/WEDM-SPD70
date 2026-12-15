// Dostep z Pythona (ctypes) do struktur kodu czujnika - symulacja na PC.
#include "obroty.h"
#include "podglad.h"
int sym_rozm_obr(void) { return (int)sizeof(obroty_t); }
int sym_rozm_pod(void) { return (int)sizeof(podglad_t); }
void sym_stan(const obroty_t * o, int32_t w[8])
{
    w[0] = o->kat; w[1] = (int32_t)o->obroty; w[2] = o->stan; w[3] = (int32_t)o->okres_chw;
    w[4] = o->cx; w[5] = o->cz; w[6] = o->start; w[7] = (int32_t)o->t_zdarz;
}
// odstep do nastepnej probki (tykniecia 1/256 s) i ODR akcelerometru - ta sama funkcja co w czujniku
uint32_t sym_odstep(const obroty_t * o, uint32_t t) { return obroty_odstep(o, t); }
int sym_odr(const obroty_t * o) { return o->odr; }
