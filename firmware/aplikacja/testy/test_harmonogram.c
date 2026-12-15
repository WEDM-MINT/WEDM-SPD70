// Testy harmonogram.c: przewiniecie licznika 24-bitowego RTC1 i czasu 32-bitowego, warunek snu, plan budzika. .
#include <stdio.h>
#include "../harmonogram.h"
static int bledy = 0;
#define BLAD(...) do { bledy++; printf("BLAD: " __VA_ARGS__); printf("\n"); } while (0)

int main(void)
{
    // zegar: licznik 24-bitowy rosnie co 1..5 s (1280 tykniec) i przewija sie; czas 32-bitowy ma rosnac rowno, tez przez 2^32
    for (int przebieg = 0; przebieg < 2; przebieg++)
    {
        hm_zegar_t z = { 0, 0 };
        uint64_t prawda = przebieg ? 0xFFFFF000ull : 0xFFF000ull;       // przebieg 1: tuz przed przewinieciem 32-bitowym
        z.gora = (uint32_t)(prawda & ~0xFFFFFFull); z.ost = (uint32_t)(prawda & 0xFFFFFF);
        uint32_t ost = (uint32_t)prawda;
        for (int k = 0; k < 200000; k++)
        {
            prawda += 1 + (uint64_t)(k * 7919) % 1280;                 // odstepy 1..1280 tykniec (do 5 s)
            uint32_t t = hm_zegar(&z, (uint32_t)(prawda & 0xFFFFFF));
            if ((uint32_t)(t - ost) != (uint32_t)(1 + (k * 7919) % 1280)) { BLAD("zegar przebieg %d krok %d: skok %u", przebieg, k, (uint32_t)(t - ost)); break; }
            ost = t;
        }
    }
    // pozniejszy
    uint32_t pary[][2] = { {10, 20}, {0xFFFFFFF0u, 5}, {5, 0xFFFFFFF0u}, {0x1000000u, 0xFFFFFFu}, {7, 7} };
    uint32_t odp[] = { 20, 5, 5, 0x1000000u, 7 };
    for (int k = 0; k < 5; k++) if (hm_pozniejszy(pary[k][0], pary[k][1]) != odp[k]) BLAD("pozniejszy %d", k);
    // sen: po 5 min bez ruchu i bez zmiany BLE; przewiniecie 32-bitowe w srodku
    const uint32_t PO = 5u * 60u * 256u;
    uint32_t baza[] = { 1000, 0xFFFFFF00u, 0xFFFFF000u };
    for (int b = 0; b < 3; b++)
    {
        uint32_t t0 = baza[b];
        // ruch o t0, BLE 100 tykniec wczesniej: spimy dopiero po PO od ruchu
        if (hm_czas_na_sen(1, 0, 0, t0 + PO, t0, t0 - 100, PO)) BLAD("sen %d: za wczesnie (rowno PO)", b);
        if (!hm_czas_na_sen(1, 0, 0, t0 + PO + 1, t0, t0 - 100, PO)) BLAD("sen %d: za pozno", b);
        // BLE pozniej niz ruch: licznik PO od zmiany BLE
        if (hm_czas_na_sen(1, 0, 0, t0 + PO + 1, t0 - 1000, t0 + 50, PO)) BLAD("sen %d: BLE nowsze niz ruch ignorowane", b);
        if (!hm_czas_na_sen(1, 0, 0, t0 + PO + 51, t0 - 1000, t0 + 50, PO)) BLAD("sen %d: BLE nowsze, po PO nie spi", b);
        // warunki: ruch, polaczenie, zmiana BLE blokuja sen
        if (hm_czas_na_sen(0, 0, 0, t0 + 2 * PO, t0, t0, PO)) BLAD("sen %d: w ruchu", b);
        if (hm_czas_na_sen(1, 1, 0, t0 + 2 * PO, t0, t0, PO)) BLAD("sen %d: z polaczeniem", b);
        if (hm_czas_na_sen(1, 0, 1, t0 + 2 * PO, t0, t0, PO)) BLAD("sen %d: przy zmianie BLE", b);
    }
    // budzik: plan i spozniony przez cala przestrzen licznika 24 bity
    uint32_t cc = 0;
    if (!hm_budzik_plan(1, 100, &cc)) BLAD("plan: 1 tykniecie ma byc TICK");
    if (!hm_budzik_plan(0, 100, &cc)) BLAD("plan: 0 tykniec ma byc TICK");
    uint32_t liczniki[] = { 0, 100, 0xFFFFF0u, 0xFFFFFEu, 0xFFFFFFu, 0x800000u };
    for (int k = 0; k < 6; k++)
        for (uint32_t za = 2; za <= 1280; za += 37)
        {
            if (hm_budzik_plan(za, liczniki[k], &cc)) BLAD("plan %u: COMPARE oczekiwany", za);
            if (cc != ((liczniki[k] + za) & 0xFFFFFF)) BLAD("plan: CC %u dla licznika %u za %u", cc, liczniki[k], za);
            if (hm_budzik_spozniony(cc, liczniki[k])) BLAD("spozniony: budzik za %u tykniec uznany za spozniony (licznik %u)", za, liczniki[k]);
            // licznik zdazyl odliczyc 1 tykniecie przed zapisem CC: za = 2 -> zostalo 1 -> spozniony
            if (za == 2 && !hm_budzik_spozniony(cc, (liczniki[k] + 1) & 0xFFFFFF)) BLAD("spozniony: zostalo 1 tykniecie ma byc spozniony");
            // licznik juz minal CC (przerwanie SoftDevice trwalo dluzej): spozniony, takze przez przewiniecie
            if (!hm_budzik_spozniony(cc, (cc + 5) & 0xFFFFFF)) BLAD("spozniony: CC w przeszlosci (za %u, licznik %u)", za, liczniki[k]);
            if (!hm_budzik_spozniony(cc, cc)) BLAD("spozniony: CC == licznik");
        }
    printf(bledy ? "TESTY HARMONOGRAMU: %d bledow\n" : "TESTY HARMONOGRAMU OK\n", bledy);
    return bledy != 0;
}
