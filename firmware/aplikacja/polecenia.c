// Rozpoznawanie polecen konsoli SPD70W.
// Terminale BLE dopisuja czesto \r\n albo spacje - obcinamy je, wielkosc liter bez znaczenia.
#include "polecenia.h"

static int rowne(const char * a, const char * b, unsigned n)
{
    for (unsigned i = 0; i < n; i++) if ((a[i] >= 'A' && a[i] <= 'Z' ? a[i] + 32 : a[i]) != b[i]) return 0;
    return 1;
}

void polecenie_rozpoznaj(const char * tekst, polecenie_t * w)
{
    w->rodzaj = POL_NIEZNANE; w->arg1 = 0; w->arg2 = 0;
    while (*tekst == ' ') tekst++;
    unsigned n = pol_dl(tekst);
    while (n && (tekst[n-1] == '\r' || tekst[n-1] == '\n' || tekst[n-1] == ' ')) n--;
    if (n == 4 && rowne(tekst, "info", 4))  { w->rodzaj = POL_INFO; return; }
    if (n == 5 && rowne(tekst, "pomoc", 5)) { w->rodzaj = POL_POMOC; return; }
    if (n == 4 && rowne(tekst, "help", 4))  { w->rodzaj = POL_POMOC; return; }
    if (n == 3 && rowne(tekst, "dfu", 3))   { w->rodzaj = POL_DFU; return; }
    if (n == 5 && rowne(tekst, "reset", 5)) { w->rodzaj = POL_RESET; return; }
    if (n >= 5 && rowne(tekst, "pod ", 4))   // podglad dla PC, "pod N [PROG]"
    {
        unsigned i = 4, prog = 0, cyfry = 0;
        if (tekst[i] < '0' || tekst[i] > '3') return;
        w->arg1 = (uint32_t)(tekst[i++] - '0');
        if (i < n)
        {
            if (tekst[i++] != ' ') return;
            while (i < n && tekst[i] >= '0' && tekst[i] <= '9') { prog = prog * 10 + (unsigned)(tekst[i] - '0'); i++; cyfry++; }
            if (!cyfry || cyfry > 5 || i != n || prog > 16000) return;
        }
        w->rodzaj = POL_POD; w->arg2 = (int)prog;
        return;
    }
    // polecenia diagnostyczne pin/piny/acc/obr usuniete (rozpoznanie plytki zakonczone, dane daje podglad)
}
