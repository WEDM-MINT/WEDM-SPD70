#include "harmonogram.h"

uint32_t hm_zegar(hm_zegar_t * z, uint32_t c)
{
    c &= HM_RTC_MASKA;
    if (c < z->ost) z->gora += HM_RTC_MASKA + 1;
    z->ost = c;
    return z->gora + c;
}

uint32_t hm_pozniejszy(uint32_t a, uint32_t b)
{
    return (int32_t)(a - b) >= 0 ? a : b;
}

int hm_czas_na_sen(int postoj, int polaczen, int ble_zm, uint32_t t, uint32_t t_ruch, uint32_t t_ble, uint32_t po)
{
    // od = pozniejszy z (ostatni ruch, ostatnia zmiana BLE); roznica czasow, nie porownanie wartosci
    uint32_t od = (t - t_ruch < t - t_ble) ? t_ruch : t_ble;
    return postoj && !polaczen && !ble_zm && t - od > po;
}

int hm_budzik_plan(uint32_t za, uint32_t licznik24, uint32_t * cc)
{
    if (za <= 1) return 1;
    *cc = (licznik24 + za) & HM_RTC_MASKA;
    return 0;
}

int hm_budzik_spozniony(uint32_t cc, uint32_t licznik24)
{
    uint32_t zostalo = (cc - licznik24) & HM_RTC_MASKA;
    return zostalo < 2 || zostalo > 0x800000;
}
