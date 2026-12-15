// SPD70W - wlasny program czujnika predkosci iGPSPORT SPD70 (nRF52810, pakiet radiowy S312 albo S112).
//  - predkosc przez Bluetooth: standardowe CSC (0x1816) dla kazdego licznika i telefonu oraz wlasna
//    charakterystyka 0xFF70 z gotowa predkoscia (wlasny.c, docs/PROTOKOL_BLE.md),
//  - konsola polecen przez Bluetooth (usluga NUS - dziala z kazdym terminalem BLE UART),
//  - polecenie "dfu" -> bootloader SPD70_DFU (aktualizacja bezprzewodowa, obudowa moze byc zamknieta),
//  - szybki start i stop, liczenie obrotow z akcelerometru (obroty.c),
//  - zegar RTC1 256 Hz, procesor budzony tylko budzikiem na chwile nastepnego odczytu: 8-24 odczyty na obrot
//    wg drgan nawierzchni, na postoju 8/s przez 10 s, potem 2/s,
//  - pelny sen (radio wylaczone) po 5 min bez ruchu i bez polaczenia, ruch sprawdzany co 1 s, po 18 min co 5 s,
//  - odczyt akcelerometru przez TWIM0 + EasyDMA, procesor spi w czasie wymiany,
//  - dwa polaczenia naraz (licznik + telefon/PC), watchdog 15 s,
//  - podglad surowych probek dla PC (polecenie "pod N", podglad.c),
//  - bez snprintf i bez modulu ble_nus z SDK (miejsce: program max 16 kB).
// Zegar 32 kHz z RC, bo kwarc na sprawdzonej plytce nie startuje.

#include <stdint.h>
#include <string.h>
#include "nrf.h"
#include "nrf_sdm.h"
#include "nrf_nvic.h"
#include "nrf_soc.h"
#include "harmonogram.h"
#include "nrf_sdh.h"
#include "nrf_sdh_ble.h"
#include "ble.h"
#include "ble_hci.h"
#include "app_error.h"
#include "polecenia.h"
#include "obroty.h"
#include "strony.h"
#include "podglad.h"
#include "wlasny.h"

#define WERSJA          "33"
#define NAZWA           "SPD70W"
#define CONN_CFG_TAG    1
#define OBS_PRIO        3
#define ADV_CO_MS       1000            // reklama co 1 s - kompromis zasieg wykrycia / bateria
#define BOOTLOADER_DFU  0xB1            // wartosc GPREGRET, ktora bootloader SDK traktuje jako "wejdz w DFU"

// Pelny sen po 5 min bez ruchu (swiatla do ok. 160 s, przejazd kolejowy do 5 min)
#define TYKN_NA_S OBR_HZ                // zegar RTC1: 256 tykniec/s (prescaler 127)
#define SEN_PO_TYKN     (5u * 60u * TYKN_NA_S)
#define SEN_BUDZ_KAT    480             // 30 st. obrotu kola miedzy probkami co 1 s = budzenie
// Rower stoi ponad 0,3 h (np. noc) -> gleboki sen, ruch sprawdzany co 5 s (nie co 1 s).
// Kosztem: po dlugim postoju czujnik budzi sie do 5 s po ruszeniu (ok. 10-20 m jazdy bez liczenia).
#define SEN_GLEB_PO     (18u * 60u * TYKN_NA_S)
#define SEN_GLEB_CO     (5u * TYKN_NA_S)
#define CSC_CO_TYKN     (TYKN_NA_S / 4) // pomiar BLE CSC najczesciej co 0,25 s

// Polaczenia: dwa, bo licznik trzymal jedyne i telefon/PC nie mogly sie dostac do czujnika, takze do aktualizacji.
#define LACZA NRF_SDH_BLE_PERIPHERAL_LINK_COUNT
typedef struct {
    uint16_t conn;
    volatile uint8_t nus, csc, wl;   // wlaczone powiadomienia: konsola, CSC, wlasny protokol
    volatile uint8_t nowe;           // 1 = swiezo polaczony, petla glowna wpisze t
    uint32_t t;                      // polaczenie albo ostatnie polecenie (tykniecia)
} lacze_t;
static lacze_t m_l[LACZA];
static lacze_t * volatile m_rest_l;   // lacze, z ktorego przyszlo dfu/reset
static lacze_t * volatile m_kons;    // lacze, z ktorego przyszlo ostatnie polecenie (odpowiedzi i podglad)
static lacze_t * lacze(uint16_t conn)
{
    for (int k = 0; k < LACZA; k++) if (m_l[k].conn == conn) return &m_l[k];
    return NULL;
}
static int polaczen(void)
{
    int n = 0;
    for (int k = 0; k < LACZA; k++) n += m_l[k].conn != BLE_CONN_HANDLE_INVALID;
    return n;
}
static uint16_t m_nus_rx, m_nus_tx, m_nus_cccd;
static volatile uint8_t m_rekl;      // 1 = reklama nadaje
static uint8_t  m_rekl_blad;         // ostatni blad startu reklamy ("info")
static uint8_t  m_adv_handle = BLE_GAP_ADV_SET_HANDLE_NOT_SET;
static uint8_t  m_adv_dane[31];
static uint8_t  m_odp_dane[31];
static volatile bool    m_tx_wolne = true;
static char     m_polecenie[64];
static volatile bool    m_jest_polecenie = false;
static volatile uint8_t m_po_rozlaczeniu = 0;   // 0 nic, 1 reset, 2 dfu
static volatile uint8_t m_restart = 0;          // ustawiane po rozlaczeniu, wykonuje petla glowna
static uint32_t m_przyczyna_resetu;

void app_error_fault_handler(uint32_t id, uint32_t pc, uint32_t info)
{
    (void)id; (void)pc; (void)info;
    NVIC_SystemReset();
}

// HardFault (np. zly dostep do pamieci) zawieszal czujnik na baterii az do jej wyjecia
void HardFault_Handler(void)
{
    NVIC_SystemReset();
}

void app_error_handler_bare(ret_code_t err)
{
    (void)err;
    NVIC_SystemReset();
}

// ---- czas od startu: RTC1 (RTC0 zajmuje SoftDevice), 256 tykniec na sekunde ----
// 32 Hz zamiast 8 - kazde tykniecie budzilo procesor na probke akcelerometru.
// 256 Hz, ale procesor budzi tylko COMPARE0 na chwile nastepnej probki (odstep z obroty_odstep) -
// tykniecia 256 Hz bez przerwania nic nie kosztuja. Odstep 1 tykniecia = przerwanie TICK (CC nie moze byc COUNTER+1).
// Licznik 24-bit przy 256 Hz przewija sie po ok. 18 h. Czas jest
// rozszerzany do 32 bitow w zegar() - po przewinieciu ogranicznik odstepow obrotow (obroty.c) uznawal kazdy
// obrot za "zbyt wczesny" i licznik nie dostawal obrotow do konca jazdy. zegar() wolany tylko z petli glownej;
// budzik co najwyzej 5 s (sen), wiec przewiniecia nie zgubi.
static hm_zegar_t m_hm_zegar;
static uint32_t zegar(void) { return hm_zegar(&m_hm_zegar, NRF_RTC1->COUNTER); }
static volatile uint8_t m_tyk = 0;
void RTC1_IRQHandler(void)
{
    if (NRF_RTC1->EVENTS_COMPARE[1]) { NRF_RTC1->EVENTS_COMPARE[1] = 0; if (!NRF_RTC1->EVENTS_TICK && !NRF_RTC1->EVENTS_COMPARE[0]) return; }  // limit czasu I2C
    NRF_RTC1->EVENTS_TICK = 0;
    NRF_RTC1->EVENTS_COMPARE[0] = 0;   // budzik (sen i odczyty) zamiast tykniec
    m_tyk = 1;
}
static void czas_start(void)
{
    NRF_RTC1->PRESCALER = 32768 / TYKN_NA_S - 1;
    NVIC_SetPriority(RTC1_IRQn, 6);
    NVIC_EnableIRQ(RTC1_IRQn);
    NRF_RTC1->TASKS_START = 1;
}
// Budzik za `za` tykniec (>= 1): COMPARE0, a przy 1 tyknieciu przerwanie TICK (CC = COUNTER + 1 mogloby nie wyzwolic zdarzenia).
// Zabezpieczenie przed budzikiem w przeszlosci (przerwanie SoftDevice trwalo dluzej niz odstep): przerwanie wyzwalane programowo.
static void budzik(uint32_t za)
{
    NRF_RTC1->EVENTS_TICK = 0; NRF_RTC1->EVENTS_COMPARE[0] = 0;
    uint32_t cc = 0;
    if (hm_budzik_plan(za, NRF_RTC1->COUNTER, &cc))
    {
        NRF_RTC1->INTENCLR = RTC_INTENSET_COMPARE0_Msk;
        NRF_RTC1->EVTENCLR = RTC_EVTEN_COMPARE0_Msk;
        NRF_RTC1->EVTENSET = RTC_EVTEN_TICK_Msk;
        NRF_RTC1->INTENSET = RTC_INTENSET_TICK_Msk;
        return;
    }
    // zdarzenie TICK nieuzywane - wylaczone (EVTEN), zeby nie wyzwalalo PPI/zdarzen bez potrzeby
    NRF_RTC1->INTENCLR = RTC_INTENSET_TICK_Msk;
    NRF_RTC1->EVTENCLR = RTC_EVTEN_TICK_Msk;
    NRF_RTC1->CC[0] = cc;
    NRF_RTC1->EVTENSET = RTC_EVTEN_COMPARE0_Msk;
    NRF_RTC1->INTENSET = RTC_INTENSET_COMPARE0_Msk;
    if (hm_budzik_spozniony(cc, NRF_RTC1->COUNTER)) NVIC_SetPendingIRQ(RTC1_IRQn);
}

// ---- napiecie zasilania (SAADC, wejscie VDD, wzmocnienie 1/6, ref 0,6 V -> zakres 3,6 V) ----
static uint32_t vdd_mv(void)
{
    static volatile int16_t wynik;
    NRF_SAADC->RESOLUTION = SAADC_RESOLUTION_VAL_12bit;
    NRF_SAADC->CH[0].PSELP = SAADC_CH_PSELP_PSELP_VDD;
    NRF_SAADC->CH[0].PSELN = SAADC_CH_PSELN_PSELN_NC;
    NRF_SAADC->CH[0].CONFIG = (SAADC_CH_CONFIG_GAIN_Gain1_6 << SAADC_CH_CONFIG_GAIN_Pos) |
                              (SAADC_CH_CONFIG_TACQ_10us << SAADC_CH_CONFIG_TACQ_Pos);
    NRF_SAADC->RESULT.PTR = (uint32_t)&wynik;
    NRF_SAADC->RESULT.MAXCNT = 1;
    NRF_SAADC->ENABLE = 1;
    NRF_SAADC->EVENTS_CALIBRATEDONE = 0; NRF_SAADC->TASKS_CALIBRATEOFFSET = 1; while (!NRF_SAADC->EVENTS_CALIBRATEDONE) {}
    NRF_SAADC->EVENTS_STARTED = 0; NRF_SAADC->TASKS_START = 1; while (!NRF_SAADC->EVENTS_STARTED) {}
    NRF_SAADC->EVENTS_END = 0; NRF_SAADC->TASKS_SAMPLE = 1; while (!NRF_SAADC->EVENTS_END) {}
    NRF_SAADC->EVENTS_STOPPED = 0; NRF_SAADC->TASKS_STOP = 1; while (!NRF_SAADC->EVENTS_STOPPED) {}
    NRF_SAADC->ENABLE = 0;   // wylaczony = brak poboru pradu
    NRF_SAADC->CH[0].PSELP = 0;
    int32_t w = wynik < 0 ? 0 : wynik;
    return (uint32_t)(w * 3600 / 4096);
}

// ---- wysylanie tekstu do konsoli (paczki po 20 bajtow) ----
static uint32_t wyslij(uint16_t conn, uint16_t uchwyt, const uint8_t * d, uint16_t dl)
{
    ble_gatts_hvx_params_t hp = { .handle = uchwyt, .type = BLE_GATT_HVX_NOTIFICATION, .p_len = &dl, .p_data = d };
    return sd_ble_gatts_hvx(conn, &hp);
}
static int kons_jest(void) { return m_kons && m_kons->conn != BLE_CONN_HANDLE_INVALID && m_kons->nus; }
static void pisz(const char * t)
{
    uint16_t dl = (uint16_t)pol_dl(t);
    while (dl > 0 && kons_jest())
    {
        uint16_t n = dl > 20 ? 20 : dl;
        m_tx_wolne = false;
        uint32_t err = wyslij(m_kons->conn, m_nus_tx, (const uint8_t *)t, n);
        if (err == NRF_ERROR_RESOURCES)
        {
            // Zerwanie lacza moze trwac do 32 s (limit ustala telefon) - WDT karmiony tu najwyzej 35 s, zeby nie zrestartowal licznika obrotow
            uint32_t t0 = zegar();
            while (!m_tx_wolne && kons_jest()) { sd_app_evt_wait(); if (zegar() - t0 < 35u * 256u) NRF_WDT->RR[0] = WDT_RR_RR_Reload; }
            continue;
        }
        if (err != NRF_SUCCESS) return;
        t += n; dl -= n;
    }
}

// wlasne skladanie tekstu zamiast snprintf (ok. 1-2 kB mniej - program musi sie zmiescic w 16 kB).
static char * tx(char * p, const char * s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char * lc(char * p, int32_t v)
{
    char b[12]; int n = 0;
    uint32_t u = v < 0 ? (uint32_t)(-v) : (uint32_t)v;
    if (v < 0) *p++ = '-';
    do { b[n++] = (char)('0' + u % 10); u /= 10; } while (u);
    while (n) *p++ = b[--n];
    *p = 0;
    return p;
}

// ---- piny ----
// dioda - 14 zasilanie (0 = wl.), 5 zielona, 6 czerwona (0 = swieci).

// Akcelerometr: I2C SDA=P0.10 SCL=P0.09, adres 0x19, WHO_AM_I(0x0F)=0x11 - prawdopodobnie
// Silan SC7A20 (mapa rejestrow jak ST LIS2DH12). Bez zewnetrznych podciagniec - podciaga procesor. Pin 12 nie ruszac (CS?).
#define ACC_SDA 10
#define ACC_SCL 9
#define ACC_ADR 0x19
// 100 Hz (bylo 50). W trybie wysokiej rozdzielczosci (HR w CTRL_REG4) filtr ukladu ma pasmo
// ODR/9 (ST AN5005) - przy 50 Hz ok. 5,6 Hz, a kolo przy 40 km/h kreci sie ok. 5,5 obr/s: okrag grawitacji malal
// z 1000 do 380 mg i obroty ginely. 100 Hz = pasmo ok. 11 Hz; odczyt 32 Hz trafia tez w rowniejsze chwile.
#define ACC_RUCH 0x57                   // CTRL_REG1: 100 Hz, osie X Y Z
#define ACC_400  0x77                   // CTRL_REG1: 400 Hz, osie X Y Z
#define ACC_1HZ  0x17                   // CTRL_REG1: 1 Hz (pelny sen)
static uint8_t m_odr;                   // ustawiony ODR: 0 = 100 Hz, 1 = 400 Hz
// TWIM0 z EasyDMA sam robi cala wymiane, procesor
// w tym czasie spi (dawniej ok. 2 ms pracy na odczyt = 95 % zajetosci). 100 kHz, bo linie podciaga tylko procesor (ok. 13 kom).
// Kazda wymiana ma limit czasu - gdy akcelerometr nie odpowiada albo linia wisi, petla glowna i BLE (DFU!) dzialaja dalej.
static volatile uint8_t m_twi;          // 1 = koniec wymiany
static uint8_t m_spij;                  // 1 = BLE wlaczone: czekanie w uspieniu; wczesniej zegar LF moze jeszcze stac - liczymy petle
static uint8_t m_twi_tx[2], m_twi_rx[6];
void TWIM0_TWIS0_TWI0_IRQHandler(void)
{
    if (NRF_TWIM0->EVENTS_ERROR) { NRF_TWIM0->EVENTS_ERROR = 0; NRF_TWIM0->TASKS_STOP = 1; }   // brak ACK: STOP konczy wymiane
    if (NRF_TWIM0->EVENTS_STOPPED) { NRF_TWIM0->EVENTS_STOPPED = 0; m_twi = 1; }
}
static int acc_wymiana(uint32_t n_tx, uint32_t n_rx)     // 1 = udana
{
    // TWIM wymaga pinow: wejscie, podciagniecie, otwarty dren (S0D1)
    const uint32_t pin = (GPIO_PIN_CNF_PULL_Pullup << GPIO_PIN_CNF_PULL_Pos) | (GPIO_PIN_CNF_DRIVE_S0D1 << GPIO_PIN_CNF_DRIVE_Pos);
    NRF_TWIM_Type * T = NRF_TWIM0;
    NRF_P0->PIN_CNF[ACC_SDA] = pin; NRF_P0->PIN_CNF[ACC_SCL] = pin;
    T->PSEL.SDA = ACC_SDA; T->PSEL.SCL = ACC_SCL;
    T->FREQUENCY = TWIM_FREQUENCY_FREQUENCY_K100; T->ADDRESS = ACC_ADR;
    T->TXD.PTR = (uint32_t)m_twi_tx; T->TXD.MAXCNT = n_tx;
    T->RXD.PTR = (uint32_t)m_twi_rx; T->RXD.MAXCNT = n_rx;
    T->SHORTS = n_rx ? TWIM_SHORTS_LASTTX_STARTRX_Msk | TWIM_SHORTS_LASTRX_STOP_Msk : TWIM_SHORTS_LASTTX_STOP_Msk;
    T->EVENTS_STOPPED = 0; T->EVENTS_ERROR = 0; T->ERRORSRC = T->ERRORSRC;
    T->INTENSET = TWIM_INTENSET_STOPPED_Msk | TWIM_INTENSET_ERROR_Msk;
    NVIC_SetPriority(TWIM0_TWIS0_TWI0_IRQn, 6); NVIC_EnableIRQ(TWIM0_TWIS0_TWI0_IRQn);
    m_twi = 0;
    T->ENABLE = TWIM_ENABLE_ENABLE_Enabled;
    uint32_t t0 = NRF_RTC1->COUNTER;
    if (m_spij)
    {
        // budzik awaryjny na COMPARE1 (wymiana trwa ok. 0,9 ms, limit 3-4 tykniecia = ok. 12-16 ms)
        NRF_RTC1->EVENTS_COMPARE[1] = 0; NRF_RTC1->CC[1] = (t0 + 4) & 0xFFFFFF;
        NRF_RTC1->EVTENSET = RTC_EVTEN_COMPARE1_Msk; NRF_RTC1->INTENSET = RTC_INTENSET_COMPARE1_Msk;
    }
    T->TASKS_STARTTX = 1;
    if (m_spij)
    {
        while (!m_twi && ((NRF_RTC1->COUNTER - t0) & 0xFFFFFF) < 4) sd_app_evt_wait();
        NRF_RTC1->INTENCLR = RTC_INTENSET_COMPARE1_Msk; NRF_RTC1->EVTENCLR = RTC_EVTEN_COMPARE1_Msk;
    }
    else for (volatile uint32_t k = 0; k < 100000 && !m_twi; k++) {}
    int ok = m_twi && !T->ERRORSRC && T->TXD.AMOUNT == n_tx && (!n_rx || T->RXD.AMOUNT == n_rx);  // bez odczytu AMOUNT zostaje z poprzedniej wymiany
    T->INTENCLR = 0xFFFFFFFF;
    T->ENABLE = 0;                      // wylaczony = brak poboru pradu
    // Nieudana: uklad przerwany w polowie bajtu (np. restart procesora) moze trzymac SDA - 9 taktow SCL go odblokowuje
    if (!ok) for (int k = 0; k < 18; k++)
    {
        if (k & 1) NRF_P0->DIRCLR = 1u << ACC_SCL; else { NRF_P0->OUTCLR = 1u << ACC_SCL; NRF_P0->DIRSET = 1u << ACC_SCL; }
        for (volatile int i = 0; i < 40; i++) {}
    }
    return ok;
}
static void acc_zapisz(uint8_t rej, uint8_t w)
{
    m_twi_tx[0] = rej; m_twi_tx[1] = w;
    if (!acc_wymiana(2, 0)) acc_wymiana(2, 0);      // zapis ustawia zakres i czestotliwosc - jedna ponowna proba
}
// wlasne proste memcpy zamiast bibliotecznego (308 B) - program ma sie zmiescic
// w 16 kB aplikacji; kopiujemy tylko male struktury, szybkosc bez znaczenia
__attribute__((optimize("no-tree-loop-distribute-patterns")))
void * memcpy(void * d, const void * s, size_t n)
{
    uint8_t * a = d; const uint8_t * b = s;
    while (n--) *a++ = *b++;
    return d;
}
static obroty_t m_obr;
static podglad_t m_pod;
static wlasny_t m_wl;
static int acc_xz_y(int * x, int * y, int * z)
{
    const uint8_t * d = m_twi_rx;
    m_twi_tx[0] = 0x28 | 0x80;                       // bit 7 = kolejne rejestry
    if (!acc_wymiana(1, 6)) return 0;
    // +-16 g: 8 mg na jednostke (po przesunieciu o 4). ten uklad (SC7A20?) ma 8, nie 12 jak ST LIS2DH12 -
    // przy 12 spoczynek dawal 1530 mg zamiast ok. 1000.
    *x = ((int16_t)(d[0] | d[1] << 8) >> 4) * 8;
    *y = ((int16_t)(d[2] | d[3] << 8) >> 4) * 8;
    *z = ((int16_t)(d[4] | d[5] << 8) >> 4) * 8;
    return 1;
}
static void acc_start(void)
{
    // zakres +-16 g - na piascie sila odsrodkowa dochodzi do 5-8 g (przy +-2 g obcinalo).
    acc_zapisz(0x20, ACC_RUCH);
    acc_zapisz(0x23, 0xB8);   // CTRL_REG4: BDU, +-16 g, wysoka rozdzielczosc
    obroty_init(&m_obr);
}
static int acc_probka(uint32_t t)
{
    int x, y, z;
    if (!acc_xz_y(&x, &y, &z)) return 0;
    int zm = obroty_probka(&m_obr, x, z, t);
    podglad_probka(&m_pod, x, y, z, t, zm);
    wlasny_probka(&m_wl, &m_obr, zm);
    return zm;
}

// ---- BLE CSC (0x1816) ----
static uint16_t m_csc_h, m_csc_cccd, m_wl_h, m_wl_cccd;
static uint8_t m_csc_czeka = 0;
static uint32_t m_csc_t = 0;

enum { C_CZYTAJ, C_NOTIFY, C_PISZ };
static void cecha(uint16_t usluga, uint8_t typ, uint16_t uuid, uint8_t rodzaj, const uint8_t * dane, uint16_t dl, ble_gatts_char_handles_t * h)
{
    ble_gatts_char_md_t cm; memset(&cm, 0, sizeof cm);
    ble_gatts_attr_md_t cccd; memset(&cccd, 0, sizeof cccd);
    ble_gatts_attr_md_t am; memset(&am, 0, sizeof am);
    BLE_GAP_CONN_SEC_MODE_SET_NO_ACCESS(&am.read_perm);
    BLE_GAP_CONN_SEC_MODE_SET_NO_ACCESS(&am.write_perm);
    if (rodzaj == C_NOTIFY)
    {
        cm.char_props.notify = 1;
        BLE_GAP_CONN_SEC_MODE_SET_OPEN(&cccd.read_perm);
        BLE_GAP_CONN_SEC_MODE_SET_OPEN(&cccd.write_perm);
        cccd.vloc = BLE_GATTS_VLOC_STACK;
        cm.p_cccd_md = &cccd;
    }
    else if (rodzaj == C_PISZ)
    {
        cm.char_props.write = 1; cm.char_props.write_wo_resp = 1; am.vlen = 1;
        BLE_GAP_CONN_SEC_MODE_SET_OPEN(&am.write_perm);
    }
    else { cm.char_props.read = 1; BLE_GAP_CONN_SEC_MODE_SET_OPEN(&am.read_perm); }
    if (rodzaj == C_NOTIFY) am.vlen = 1;
    am.vloc = BLE_GATTS_VLOC_STACK;
    ble_uuid_t u = { .uuid = uuid, .type = typ };
    ble_gatts_attr_t av = { .p_uuid = &u, .p_attr_md = &am, .init_len = rodzaj == C_CZYTAJ ? dl : 0, .max_len = dl, .p_value = (uint8_t *)dane };
    APP_ERROR_CHECK(sd_ble_gatts_characteristic_add(usluga, &cm, &av, h));
}

static void uslugi_start(void)
{
    // Konsola NUS: ta sama baza UUID i kolejnosc co w module SDK. Ma zostac pierwsza, a 0xFF70 ostatnia - telefon
    // pamieta numery uchwytow ze starszych wersji.
    static const ble_uuid128_t baza = {{0x9E,0xCA,0xDC,0x24,0x0E,0xE5,0xA9,0xE0,0x93,0xF3,0xA3,0xB5,0x00,0x00,0x40,0x6E}};
    ble_uuid_t un = { .uuid = 0x0001 };
    uint16_t nh;
    ble_gatts_char_handles_t hn;
    APP_ERROR_CHECK(sd_ble_uuid_vs_add(&baza, &un.type));
    APP_ERROR_CHECK(sd_ble_gatts_service_add(BLE_GATTS_SRVC_TYPE_PRIMARY, &un, &nh));
    cecha(nh, un.type, 0x0002, C_PISZ, NULL, 20, &hn); m_nus_rx = hn.value_handle;
    cecha(nh, un.type, 0x0003, C_NOTIFY, NULL, 20, &hn); m_nus_tx = hn.value_handle; m_nus_cccd = hn.cccd_handle;
    ble_uuid_t u = { .uuid = 0x1816, .type = BLE_UUID_TYPE_BLE };
    uint16_t sh;
    APP_ERROR_CHECK(sd_ble_gatts_service_add(BLE_GATTS_SRVC_TYPE_PRIMARY, &u, &sh));
    static const uint8_t cechy[2] = {0x01, 0x00};   // tylko obroty kola
    static const uint8_t polozenie = 4;             // przednie kolo - jak fabryczny program SPD70
    ble_gatts_char_handles_t h;
    cecha(sh, BLE_UUID_TYPE_BLE, 0x2A5B, C_NOTIFY, NULL, 7, &h); m_csc_h = h.value_handle; m_csc_cccd = h.cccd_handle;
    cecha(sh, BLE_UUID_TYPE_BLE, 0x2A5C, C_CZYTAJ, cechy, 2, &h);
    cecha(sh, BLE_UUID_TYPE_BLE, 0x2A5D, C_CZYTAJ, &polozenie, 1, &h);
    cecha(sh, BLE_UUID_TYPE_BLE, 0xFF70, C_NOTIFY, NULL, WL_MAX, &h); m_wl_h = h.value_handle; m_wl_cccd = h.cccd_handle;
}

static void csc_wyslij(uint32_t t)
{
    uint8_t c[7];
    uint16_t dl = (uint16_t)csc_pomiar(&m_obr, c);
    int jest = 0, ok = 0;
    for (int k = 0; k < LACZA; k++)
        if (m_l[k].csc) { jest = 1; ok |= wyslij(m_l[k].conn, m_csc_h, c, dl) == NRF_SUCCESS; }
    // kolejka pelna - ostatni pomiar po STOP (nowy czas bez obrotu) nie moze przepasc, bo licznik
    // do nastepnego zdarzenia pokazywalby stara predkosc; ponawiane co tykniecie
    if (jest && !ok) return;
    m_csc_czeka = 0; m_csc_t = t;
}

// Wlasny protokol. Stan jest jeden: wiadomosc idzie do wszystkich zapisanych naraz (zwykle jeden licznik).
static void wlasny_wyslij(uint32_t t)
{
    uint8_t b[WL_MAX];
    for (int i = 0; i < 2; i++)
    {
        int n = wlasny_wiadomosc(&m_wl, &m_obr, t, b), ok = 0, jest = 0;
        if (!n) return;
        for (int k = 0; k < LACZA; k++)
            if (m_l[k].wl) { jest = 1; ok |= wyslij(m_l[k].conn, m_wl_h, b, (uint16_t)n) == NRF_SUCCESS; }
        if (jest && !ok) return;      // kolejka pelna - ponowi przy nastepnym tyknieciu, juz ze swiezsza predkoscia
        wlasny_wyslana(&m_wl, b, t);
    }
}

// ---- stan ruchu ----

// Restart po rozlaczeniu konsoli (odpowiedz "OK" musi wyjsc). gdy rozlaczenie sie nie uda, zdarzenia
// DISCONNECTED nie bedzie i czujnik czekalby bez konca - wtedy restart od razu.
static void restart(uint8_t jak)
{
    // m_kons moze sie zmienic (polecenie z drugiego lacza) zanim rozlaczenie dojdzie - pamietamy to lacze
    m_po_rozlaczeniu = jak; m_rest_l = m_kons;
    if (!m_rest_l || sd_ble_gap_disconnect(m_rest_l->conn, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION) != NRF_SUCCESS) m_restart = jak;
}

static void wykonaj(const char * tekst)
{
    polecenie_t p;
    char b[64], * q;
    polecenie_rozpoznaj(tekst, &p);
    switch (p.rodzaj)
    {
        case POL_INFO:
            q = tx(b, "SPD70W v" WERSJA " vdd="); q = lc(q, (int32_t)vdd_mv()); tx(q, "mV\r\n"); pisz(b);
            q = tx(b, "reset="); q = lc(q, (int32_t)m_przyczyna_resetu); q = tx(q, " czas="); q = lc(q, (int32_t)(zegar() / TYKN_NA_S));
            tx(q, "s\r\n"); pisz(b);
            q = tx(b, "polaczen="); q = lc(q, polaczen()); q = tx(q, " rekl_blad="); q = lc(q, m_rekl_blad); tx(q, "\r\n"); pisz(b);
            break;
        case POL_POMOC:
            pisz("info dfu reset pod 0-3 [prog]\r\n");
            break;
        case POL_DFU:
            pisz("OK dfu - rozlaczam\r\n");
            restart(2);
            break;
        case POL_RESET:
            pisz("OK reset\r\n");
            restart(1);
            break;
        case POL_POD:
            podglad_tryb(&m_pod, (uint8_t)p.arg1, (int16_t)p.arg2);
            q = tx(b, "OK pod "); q = lc(q, (int32_t)m_pod.tryb); q = tx(q, " prog="); q = lc(q, m_pod.prog); tx(q, "\r\n"); pisz(b);
            break;
        default:        pisz("BLAD nieznane (pomoc)\r\n"); break;
    }
}

// ---- Bluetooth ----
static uint32_t m_t_ble = 0;           // ostatnie polaczenie/rozlaczenie - pelny sen liczony takze od niego
static volatile uint8_t m_ble_zm = 0;   // 1 = bylo polaczenie/rozlaczenie, petla glowna wpisze m_t_ble

// Blad startu reklamy nie moze zginac, bo czujnik przestaje byc widoczny. Reklame startuje
// tylko petla glowna i ponawia co 1 s, dopoki jest wolne lacze.
static void reklama_start(void)
{
    // m_rekl = 1 PRZED startem - polaczenie, ktore przyjdzie zaraz po starcie, zeruje je w przerwaniu,
    // a ustawione po starcie zostawalo 1 przy zajetym laczu (petla glowna nie ponawiala reklamy)
    m_rekl = 1;
    uint32_t e = sd_ble_gap_adv_start(m_adv_handle, CONN_CFG_TAG);
    if (e != NRF_SUCCESS && e != NRF_ERROR_INVALID_STATE) { m_rekl = 0; m_rekl_blad = (uint8_t)e; }   // INVALID_STATE = juz nadaje
}

static void zapis(lacze_t * l, ble_gatts_evt_write_t const * w)
{
    uint8_t wl = w->len == 2 ? w->data[0] & 1 : 0;
    if (w->handle == m_nus_rx)
    {
        if (m_jest_polecenie) return;                 // poprzednie jeszcze trwa
        uint16_t n = w->len;
        if (n >= sizeof m_polecenie) n = sizeof m_polecenie - 1;
        memcpy(m_polecenie, w->data, n);
        m_polecenie[n] = 0;
        // podglad zostaje tam, gdzie go wlaczono - polecenie z drugiego lacza go wylacza
        if (m_kons != l) podglad_tryb(&m_pod, POD_WYL, 0);
        m_kons = l; l->nowe = 1;
        m_jest_polecenie = true;
    }
    else if (w->handle == m_nus_cccd) l->nus = wl;
    else if (w->handle == m_csc_cccd) l->csc = wl;
    else if (w->handle == m_wl_cccd) { l->wl = wl; m_wl.pilne = 1; }
}

static void ble_zdarzenie(ble_evt_t const * e, void * ctx)
{
    (void)ctx;
    lacze_t * l;
    switch (e->header.evt_id)
    {
        case BLE_GAP_EVT_CONNECTED:
            m_rekl = 0;     // polaczenie konczy reklame; petla glowna wlaczy ja od nowa, gdy jest wolne lacze
            l = lacze(BLE_CONN_HANDLE_INVALID);
            if (l) { l->conn = e->evt.gap_evt.conn_handle; l->nowe = 1; }
            m_ble_zm = 1;   // czas wpisze petla glowna (zegar() nie z przerwania)
            break;
        case BLE_GAP_EVT_DISCONNECTED:
            l = lacze(e->evt.gap_evt.conn_handle);
            if (l)
            {
                l->conn = BLE_CONN_HANDLE_INVALID; l->nus = l->csc = l->wl = 0;
                if (l == m_kons)
                {
                    podglad_tryb(&m_pod, POD_WYL, 0);   // tryb podgladu nie przezywa rozlaczenia - bateria
                    // restart robi petla glowna - sd_nvic_SystemReset wywolany tu (przerwanie
                    // zdarzen SoftDevice) zawieszal czujnik: GPREGRET ustawiony, a resetu nie bylo.
                }
                if (m_po_rozlaczeniu && l == m_rest_l) m_restart = m_po_rozlaczeniu;
            }
            m_tx_wolne = true;
            m_ble_zm = 1;
            break;
        case BLE_GATTS_EVT_HVN_TX_COMPLETE: m_tx_wolne = true; break;
        case BLE_GATTS_EVT_WRITE:
            l = lacze(e->evt.gatts_evt.conn_handle);
            if (l) zapis(l, &e->evt.gatts_evt.params.write);
            break;
        case BLE_GAP_EVT_SEC_INFO_REQUEST:
            // telefon, ktory kiedys byl sparowany, prosi o klucz - bez odpowiedzi polaczenie wisialo
            sd_ble_gap_sec_info_reply(e->evt.gap_evt.conn_handle, NULL, NULL, NULL);
            break;
        case BLE_GAP_EVT_SEC_PARAMS_REQUEST:
            sd_ble_gap_sec_params_reply(e->evt.gap_evt.conn_handle, BLE_GAP_SEC_STATUS_PAIRING_NOT_SUPP, NULL, NULL);
            break;
        case BLE_GAP_EVT_PHY_UPDATE_REQUEST:
        {
            ble_gap_phys_t const phys = { .rx_phys = BLE_GAP_PHY_AUTO, .tx_phys = BLE_GAP_PHY_AUTO };
            sd_ble_gap_phy_update(e->evt.gap_evt.conn_handle, &phys);
            break;
        }
        case BLE_GATTS_EVT_EXCHANGE_MTU_REQUEST:
            // bez tej odpowiedzi telefon/komputer czeka i polaczenie wisi (nie ma modulu nrf_ble_gatt)
            sd_ble_gatts_exchange_mtu_reply(e->evt.gatts_evt.conn_handle, BLE_GATT_ATT_MTU_DEFAULT);
            break;
        case BLE_GATTS_EVT_SYS_ATTR_MISSING:
            sd_ble_gatts_sys_attr_set(e->evt.gatts_evt.conn_handle, NULL, 0, 0);
            break;
        case BLE_GATTC_EVT_TIMEOUT:
            sd_ble_gap_disconnect(e->evt.gattc_evt.conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
            break;
        case BLE_GATTS_EVT_TIMEOUT:
            sd_ble_gap_disconnect(e->evt.gatts_evt.conn_handle, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
            break;
        default: break;
    }
}
NRF_SDH_BLE_OBSERVER(m_ble_obs, OBS_PRIO, ble_zdarzenie, NULL);

static void ble_start(void)
{
    for (int k = 0; k < LACZA; k++) m_l[k].conn = BLE_CONN_HANDLE_INVALID;
    APP_ERROR_CHECK(nrf_sdh_enable_request());
    uint32_t ram = 0;
    APP_ERROR_CHECK(nrf_sdh_ble_default_cfg_set(CONN_CFG_TAG, &ram));
    APP_ERROR_CHECK(nrf_sdh_ble_enable(&ram));

    ble_gap_conn_sec_mode_t tryb;
    BLE_GAP_CONN_SEC_MODE_SET_OPEN(&tryb);
    APP_ERROR_CHECK(sd_ble_gap_device_name_set(&tryb, (const uint8_t *)NAZWA, pol_dl(NAZWA)));
    sd_ble_gap_appearance_set(BLE_APPEARANCE_CYCLING_SPEED_SENSOR);

    ble_gap_conn_params_t cp = {
        .min_conn_interval = 24,   // 30 ms
        .max_conn_interval = 80,   // 100 ms
        .slave_latency     = 4,    // przy bezczynnosci czujnik odzywa sie rzadziej - bateria
        .conn_sup_timeout  = 400,  // 4 s
    };
    APP_ERROR_CHECK(sd_ble_gap_ppcp_set(&cp));

    uslugi_start();

    // reklama: flagi + wyglad (czujnik predkosci) + usluga CSC 0x1816 + nazwa; odpowiedz na skan: UUID NUS
    uint8_t i = 0;
    m_adv_dane[i++] = 2; m_adv_dane[i++] = BLE_GAP_AD_TYPE_FLAGS; m_adv_dane[i++] = BLE_GAP_ADV_FLAGS_LE_ONLY_GENERAL_DISC_MODE;
    m_adv_dane[i++] = 3; m_adv_dane[i++] = BLE_GAP_AD_TYPE_APPEARANCE;
    m_adv_dane[i++] = (uint8_t)BLE_APPEARANCE_CYCLING_SPEED_SENSOR; m_adv_dane[i++] = (uint8_t)(BLE_APPEARANCE_CYCLING_SPEED_SENSOR >> 8);
    m_adv_dane[i++] = 3; m_adv_dane[i++] = BLE_GAP_AD_TYPE_16BIT_SERVICE_UUID_COMPLETE; m_adv_dane[i++] = 0x16; m_adv_dane[i++] = 0x18;
    m_adv_dane[i++] = (uint8_t)(pol_dl(NAZWA) + 1); m_adv_dane[i++] = BLE_GAP_AD_TYPE_COMPLETE_LOCAL_NAME;
    memcpy(&m_adv_dane[i], NAZWA, pol_dl(NAZWA)); i += (uint8_t)pol_dl(NAZWA);
    static const uint8_t nus_uuid[16] = {0x9E,0xCA,0xDC,0x24,0x0E,0xE5,0xA9,0xE0,0x93,0xF3,0xA3,0xB5,0x01,0x00,0x40,0x6E};
    uint8_t j = 0;
    m_odp_dane[j++] = 17; m_odp_dane[j++] = BLE_GAP_AD_TYPE_128BIT_SERVICE_UUID_COMPLETE;
    memcpy(&m_odp_dane[j], nus_uuid, 16); j += 16;

    static ble_gap_adv_data_t dane;
    dane.adv_data.p_data = m_adv_dane;      dane.adv_data.len = i;
    dane.scan_rsp_data.p_data = m_odp_dane; dane.scan_rsp_data.len = j;
    ble_gap_adv_params_t ap;
    memset(&ap, 0, sizeof ap);
    ap.properties.type = BLE_GAP_ADV_TYPE_CONNECTABLE_SCANNABLE_UNDIRECTED;
    ap.interval = (ADV_CO_MS * 1000) / 625;
    ap.duration = 0;
    ap.filter_policy = BLE_GAP_ADV_FP_ANY;
    ap.primary_phy = BLE_GAP_PHY_1MBPS;
    APP_ERROR_CHECK(sd_ble_gap_adv_set_configure(&m_adv_handle, &dane, &ap));
    reklama_start();
}

// ---- petla pomiaru: tykniecie zegara, CSC, sen ----
static uint8_t m_sen = 0;
static uint32_t m_t_lacza = 0;

static uint32_t m_t_sen;

static int usnij(uint32_t t)    // 1 = zasnal
{
    // Pelny sen: radio wylaczone, akcelerometr 1 probka/s. Budzi obrot kola o 30 st. (rusza sie rower).
    sd_ble_gap_adv_stop(m_adv_handle);
    m_rekl = 0;
    // polaczenie moglo przyjsc miedzy sprawdzeniem w tykniecie() a zatrzymaniem reklamy - wtedy bez snu
    // (lacza() wznowi reklame, gdy jest wolne lacze)
    if (polaczen() || m_ble_zm) return 0;
    m_sen = 1; m_t_sen = t;
    acc_zapisz(0x20, ACC_1HZ);
    budzik(TYKN_NA_S);
    return 1;
}

static void obudz(uint32_t t)
{
    m_sen = 0; m_odr = 0;
    acc_zapisz(0x20, ACC_RUCH);
    obroty_budz(&m_obr, t);
    budzik(OBR_ODSTEP_RUSZ);
    reklama_start();             // od razu; gdyby sie nie udalo, ponowi lacza()
}

// kto sie polaczyl i nic nie odbiera (zawieszony telefon, PC po zerwanym programie), po 20 s zwalnia
// lacze; sama konsola bez polecen i bez ruchu - po 30 min.
#define BEZ_ODBIORU (20u * TYKN_NA_S)
#define SAMA_KONSOLA (30u * 60u * TYKN_NA_S)
static void lacza(uint32_t t)
{
    for (int k = 0; k < LACZA; k++)
    {
        lacze_t * l = &m_l[k];
        if (l->conn == BLE_CONN_HANDLE_INVALID) continue;
        if (l->nowe) { l->nowe = 0; l->t = t; }
        if (l->csc || l->wl) { l->t = t; continue; }
        uint32_t od = t - l->t;
        if (od > (l->nus ? SAMA_KONSOLA : BEZ_ODBIORU) && (!l->nus || t - m_obr.t_ruch > SAMA_KONSOLA))
        {
            l->t = t;            // gdyby sie nie udalo - nastepna proba po tym samym czasie
            sd_ble_gap_disconnect(l->conn, BLE_HCI_REMOTE_USER_TERMINATED_CONNECTION);
        }
    }
    if (!m_rekl && polaczen() < LACZA && !m_po_rozlaczeniu) reklama_start();
}

// Watchdog: 15 s, dziala tez w uspieniu CPU (CONFIG bit 0), staje przy zatrzymaniu debuggerem (bit 3 = 0).
// Karmiony w tykniecie() i w pisz(): najdluzsza przerwa miedzy tykniecie() to sen 5 s (SEN_GLEB_CO); czekanie w pisz() karmi osobno (do 35 s).
// Gdy petla glowna albo budzik RTC1 stanie, procesor zrestartuje sie po 15 s. WDT nie da sie zatrzymac,
// a przezywa miekki reset - bootloader w trybie DFU karmi go sam (nrf_bootloader_wdt.c).
#define WDT_SEKUND 15
static void wdt_start(void)
{
    NRF_WDT->CONFIG = WDT_CONFIG_SLEEP_Run << WDT_CONFIG_SLEEP_Pos;
    NRF_WDT->CRV = WDT_SEKUND * 32768 - 1;
    NRF_WDT->RREN = WDT_RREN_RR0_Msk;
    NRF_WDT->TASKS_START = 1;
    NRF_WDT->RR[0] = WDT_RR_RR_Reload;
}

static void tykniecie(void)
{
    NRF_WDT->RR[0] = WDT_RR_RR_Reload;
    uint32_t t = zegar();
    if (m_sen)
    {
        acc_probka(t);
        if (obroty_drgnal(&m_obr, SEN_BUDZ_KAT)) obudz(t);
        else budzik(t - m_t_sen > SEN_GLEB_PO ? SEN_GLEB_CO : TYKN_NA_S);
        return;
    }
    // kazde obudzenie = jeden odczyt,
    // a kiedy nastepny wylicza obroty_odstep (ruch: 8-24 na obrot wg drgan; postoj: 8/s przez 10 s po zatrzymaniu, potem co 0,5 s; gdy kat sie ruszy 64/s). Zegar liczy 256 Hz
    // caly czas, ale procesor budzi tylko budzik.
    int zm = acc_probka(t);
    if (zm) m_csc_czeka = 1;
    if (m_csc_czeka && t - m_csc_t >= CSC_CO_TYKN) csc_wyslij(t);
    wlasny_wyslij(t);
    if (t - m_t_lacza >= TYKN_NA_S) { m_t_lacza = t; lacza(t); }
    if (hm_czas_na_sen(m_obr.stan == OBR_POSTOJ, polaczen(), m_ble_zm, t, m_obr.t_ruch, m_t_ble, SEN_PO_TYKN) && usnij(t)) return;
    if (m_obr.odr != m_odr)      // ODR akcelerometru wg odstepu (obroty.c, z histereza): 100 Hz wolno, 400 Hz szybko
    {
        m_odr = m_obr.odr;
        acc_zapisz(0x20, m_odr ? ACC_400 : ACC_RUCH);
    }
    budzik(obroty_odstep(&m_obr, t));
}

// Ramki podgladu: tyle, ile radio przyjmie teraz; reszta czeka w buforze (bez blokowania pomiaru).
static void pod_wysylaj(void)
{
    if (!m_pod.tryb || !kons_jest()) return;
    uint8_t b[POD_RAMKA_MAX];
    for (int k = 0; k < 4; k++)
    {
        uint16_t n = (uint16_t)podglad_ramka(&m_pod, &m_obr, zegar(), b);
        if (!n || wyslij(m_kons->conn, m_nus_tx, b, n) != NRF_SUCCESS) return;
        podglad_wyslana(&m_pod);
    }
}


int main(void)
{
    m_przyczyna_resetu = NRF_POWER->RESETREAS;
    NRF_POWER->RESETREAS = 0xFFFFFFFF;
    czas_start();
    podglad_init(&m_pod);
    wlasny_init(&m_wl);
    acc_start();
    ble_start();
    wdt_start();           // po SoftDevice, zeby WDT nie ruszyl zegara LF przed nim
    m_spij = 1;            // od teraz czekanie na I2C w uspieniu
    budzik(OBR_ODSTEP_RUSZ);
    for (;;)
    {
        if (m_ble_zm) { m_ble_zm = 0; m_t_ble = zegar(); }
        if (m_tyk) { m_tyk = 0; tykniecie(); }
        else if (m_wl.pilne) wlasny_wyslij(zegar());   // nowe powiadomienia / START / STOP nie czekaja na nastepny odczyt (postoj: odczyt najwyzej co 0,5 s)
        pod_wysylaj();
        if (m_jest_polecenie)
        {
            wykonaj(m_polecenie);
            m_jest_polecenie = false;
        }
        if (m_restart)
        {
            if (m_restart == 2)
            {
                sd_power_gpregret_clr(0, 0xFFFFFFFF);
                sd_power_gpregret_set(0, BOOTLOADER_DFU);
            }
            NVIC_SystemReset();
        }
        if (m_tyk) continue;      // budzik zadzwonil w trakcie obslugi - nie spac
        sd_app_evt_wait();
    }
}
