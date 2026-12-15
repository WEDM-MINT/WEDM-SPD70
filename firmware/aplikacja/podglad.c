// Podglad dla PC - opis i format ramek w podglad.h.
#include "podglad.h"

static int16_t abs16(int a) { return (int16_t)(a < 0 ? -a : a); }
static void u32le(uint8_t * b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16); b[3] = (uint8_t)(v >> 24); }
static void u16le(uint8_t * b, uint16_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }

void podglad_init(podglad_t * p)
{
    uint8_t * q = (uint8_t *)p;
    for (unsigned k = 0; k < sizeof *p; k++) q[k] = 0;
    p->prog = POD_PROG;
}

void podglad_tryb(podglad_t * p, uint8_t tryb, int16_t prog)
{
    p->tryb = tryb > POD_CIAGLE ? POD_CIAGLE : tryb;
    p->prog = prog > 0 ? prog : POD_PROG;
    // stare probki nie sa juz potrzebne - wysylamy od teraz (tryb 2 i tak siegnie do bufora przy zdarzeniu)
    p->wysl = p->gran = p->nast; p->ile = 0;
    p->aktywne = 0; p->luka = 0; p->zm_stan = 0;
    p->stan_teraz = 1;
}

void podglad_probka(podglad_t * p, int x, int y, int z, uint32_t t, int zm)
{
    if (!p->tryb) return;
    uint8_t fl = zm ? 2 : 0;
    if (p->ma_pop && (abs16(x - p->px) > p->prog || abs16(z - p->pz) > p->prog || abs16(y - p->py) > p->prog / 2))
        fl |= 1;
    p->px = (int16_t)x; p->py = (int16_t)y; p->pz = (int16_t)z; p->ma_pop = 1;
    p->zm_stan |= (uint8_t)(((zm & 7) << 4) | ((fl & 1) << 7));

    pod_probka_t * s = &p->r[p->nast % POD_RING];
    s->x = (int16_t)(x / 8); s->y = (int16_t)(y / 8); s->z = (int16_t)(z / 8);
    s->t = (uint16_t)(t & 0x1FFF); s->fl = fl;
    p->nast++;
    if (p->ile < POD_RING) p->ile++;
    // bufor nadpisal probki, ktorych radio nie zdazylo wyslac
    if ((uint16_t)(p->nast - p->wysl) > POD_RING) { p->wysl = (uint16_t)(p->nast - POD_RING); p->luka = 1; }

    if (p->tryb == POD_CIAGLE) { p->gran = p->nast; return; }
    if (p->tryb != POD_ZDARZ) { p->wysl = p->gran = p->nast; return; }
    // Wazne zdarzenie: wstrzas, start albo stop (sam obrot nie - jest co chwile)
    if ((fl & 1) || (zm & (OBR_ZM_START | OBR_ZM_STOP)))
    {
        if (!p->aktywne)
        {
            // 1 s z bufora przed zdarzeniem, ale bez dublowania probek z poprzedniego okna
            uint16_t od = (uint16_t)(p->nast - (p->ile < POD_PRZED ? p->ile : POD_PRZED));
            if ((int16_t)(od - p->wysl) > 0) { if (p->wysl != p->gran) p->luka = 1; p->wysl = od; }
        }
        p->aktywne = 1;
        p->do_t = t + POD_PO;
    }
    if (p->aktywne)
    {
        p->gran = p->nast;
        if ((int32_t)(t - p->do_t) >= 0) p->aktywne = 0;
    }
    else if (p->wysl == p->gran && (uint16_t)(p->nast - p->wysl) > POD_PRZED)
        p->wysl = p->gran = (uint16_t)(p->nast - POD_PRZED);   // nic do wyslania - idziemy za buforem
}

int podglad_ramka(podglad_t * p, const obroty_t * o, uint32_t t, uint8_t b[POD_RAMKA_MAX])
{
    if (!p->tryb) return 0;
    if (p->stan_teraz || t - p->t_stan >= POD_STAN_CO)
    {
        b[0] = POD_STAN_R;
        b[1] = (uint8_t)((o->stan == OBR_RUCH ? 1 : 0) | (o->start ? 2 : 0) | (o->kand ? 4 : 0) | 8 | (p->zm_stan & 0xF0));   // bit 3: zegar 256 Hz
        u32le(&b[2], t);
        u32le(&b[6], (uint32_t)o->kat);
        u32le(&b[10], o->obroty);
        u16le(&b[14], (uint16_t)o->okres_chw);
        u16le(&b[16], (uint16_t)o->cx);
        u16le(&b[18], (uint16_t)o->cz);
        p->ost_typ = POD_STAN_R; p->ost_t = t;
        return 20;
    }
    uint16_t dost = (uint16_t)(p->gran - p->wysl);
    if (!dost) return 0;
    // czekamy na 3 probki (mniej ramek), chyba ze najstarsza czeka juz 1/4 s (postoj: probki co 1/8 s)
    if (dost < 3 && (uint8_t)((uint8_t)t - (uint8_t)p->r[p->wysl % POD_RING].t) < POD_STAN_CO) return 0;
    uint8_t n = dost > 3 ? 3 : (uint8_t)dost;
    for (int k = 1; k < POD_RAMKA_MAX; k++) b[k] = 0;
    b[0] = POD_SUR;
    b[1] = (uint8_t)(n | (p->luka ? 4 : 0) | (((p->r[p->wysl % POD_RING].t >> 8) & 0x1F) << 3));   // bity 8-12 tykniecia 1. probki
    uint32_t bit = 0;
    for (uint8_t i = 0; i < n; i++)
    {
        const pod_probka_t * s = &p->r[(uint16_t)(p->wysl + i) % POD_RING];
        b[2 + i] = (uint8_t)s->t;
        b[19] |= (uint8_t)((s->fl & 3) << (2 * i));
        int16_t v[3] = { s->x, s->y, s->z };
        for (int k = 0; k < 3; k++, bit += 12)
        {
            uint32_t w = (uint32_t)v[k] & 0xFFF;
            uint32_t bajt = 5 + bit / 8, sh = bit % 8;
            b[bajt] |= (uint8_t)(w << sh);
            b[bajt + 1] |= (uint8_t)(w >> (8 - sh));
            if (sh > 4) b[bajt + 2] |= (uint8_t)(w >> (16 - sh));
        }
    }
    p->ost_typ = POD_SUR; p->ost_n = n;
    return 20;
}

void podglad_wyslana(podglad_t * p)
{
    if (p->ost_typ == POD_STAN_R) { p->t_stan = p->ost_t; p->zm_stan = 0; p->stan_teraz = 0; }
    else if (p->ost_typ == POD_SUR) { p->wysl = (uint16_t)(p->wysl + p->ost_n); p->luka = 0; }
    p->ost_typ = 0;
}
