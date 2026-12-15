# Wlasny protokol BLE czujnika SPD70W

Usluga CSC 0x1816 (ta sama co standardowa), dodatkowa charakterystyka **0xFF70**, tylko powiadomienia (notify).
Standardowe CSC 0x2A5B zostaje dla telefonu; licznik, ktory znajdzie 0xFF70, zapisuje sie TYLKO na nia.
Liczby od najmlodszego bajtu. Czas w 1/1024 s, 16 bit (zawija po 64 s), jak w CSC.

## Wiadomosc 1: predkosc (10 B)
| Bajt | Znaczenie |
|---|---|
| 0 | 0x01 = rodzaj; bit 4 (0x10) = jedzie; bit 5 (0x20) = faza startu (jeszcze przed 1. pelnym obrotem) |
| 1 | numer kolejny wiadomosci predkosci (0-255, zawija) |
| 2-3 | okres obrotu w 1/1024 s = predkosc GOTOWA z czujnika (km/h = obwod_mm * 3,6864 / okres); 0 = brak/stoi |
| 4-7 | laczna liczba obrotow (32 bit) |
| 8-9 | czas ostatniego zdarzenia (obrot / start / stop) |

Kiedy: start i stop od razu; przy zmianie predkosci o wiecej niz 0,3 km/h najczesciej co 0,25 s; bez zmian co najmniej
co 2 s jako znak zycia. Takze na postoju co 2 s (okres 0, bit "jedzie" = 0). Od razu po wlaczeniu powiadomien - 1 wiadomosc.

## Wiadomosc 2: paczka obrotow (8 + 2*(n-1) B, najwyzej 20)
| Bajt | Znaczenie |
|---|---|
| 0 | 0x02 |
| 1 | n = liczba obrotow w paczce, 1-7 |
| 2-5 | numer (laczna liczba) OSTATNIEGO obrotu w paczce |
| 6-7 | czas ostatniego obrotu |
| 8... | n-1 odstepow (16 bit) miedzy kolejnymi obrotami, od najstarszego; 0xFFFF = odstep nieznany/za dlugi |

Kiedy: gdy zbierze sie 7 obrotow albo przy STOP. Numer pierwszego obrotu = numer ostatniego - n + 1; luka wzgledem
poprzedniej paczki = zgubione czasy (dystans i tak bierze sie z lacznej liczby obrotow w wiadomosci 1).

## Licznik
- pokazuje okres z wiadomosci 1 wprost (bez sredniej i bez wlasnego spadku), zostaje tylko krok 0,5 / prog 0,3 km/h;
- "jedzie" = 0 -> od razu 0 km/h;
- brak wiadomosci dluzej niz 5 s = brak danych (zerwane polaczenie), nie postoj;
- czujnik bez 0xFF70 (stary program, obce czujniki) dziala po staremu przez 0x2A5B.
