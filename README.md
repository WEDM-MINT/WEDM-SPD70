# WEDM-SPD70

Własny program do czujnika prędkości **iGPSPORT SPD70** (montowany na piaście, bez magnesu).
**Usuwa około 5-sekundowe opóźnienie prędkości przy starcie**, które ma program fabryczny. Nadaje przez Bluetooth, a nowe wersje wgrywa się bez kabla.

Projekt hobbystyczny i nieoficjalny, niezwiązany z firmą iGPSPORT.

> **UWAGA: wgranie tego programu na zawsze usuwa program fabryczny.**
> Pamięć czujnika jest zablokowana przez producenta, więc kopii fabrycznego programu nie da się zrobić, a producent nie udostępnia go do pobrania. **Powrotu do oryginału nie ma.** Pierwsze wgranie wymaga dostępu do płytki i lutowania. Robisz to na własne ryzyko.

## Po co to powstało

Z fabrycznym programem licznik po ruszeniu długo pokazuje 0 km/h. Czujnik przez kilka sekund upewnia się, że koło się kręci, a obroty wysyła paczkami co 1-1,5 s. Ten program wykrywa ruszenie już po 1/5 obrotu koła i od razu wysyła prędkość.

| | Program fabryczny | Ten program |
|---|---|---|
| Prędkość po ruszeniu | po ok. 5 s | bez tego opóźnienia, start wykrywany po 1/5 obrotu koła |
| Zero po zatrzymaniu | po ok. 3 s | czujnik zgłasza postój po ok. 0,5 s |
| Wysyłanie obrotów | paczkami po 2-3, co 1-1,5 s | każdy obrót osobno |

Czasy fabryczne zmierzyłem na jednym egzemplarzu z licznikiem Sigma ROX 11.1, z filmu 60 klatek na sekundę. Dla nowego programu podaję działanie czujnika. To, co widać na ekranie, zależy też od licznika.

Wyjątek: po ponad 5 minutach postoju bez połączenia czujnik śpi i sprawdza ruch co 1 s, a po 18 minutach co 5 s. Wtedy pierwsze ruszenie zobaczy z takim opóźnieniem, a licznik musi się jeszcze połączyć.

## Co potrafi

- Prędkość przez standardowe Bluetooth CSC (usługa 0x1816), czyli dla liczników, zegarków i aplikacji, które obsługują czujnik prędkości Bluetooth.
- Dodatkowy, prosty protokół z gotową prędkością (charakterystyka 0xFF70). Korzysta z niego licznik [WEDM-ROX](https://github.com/WEDM-MINT/WEDM-ROX), a opis jest w [docs/PROTOKOL_BLE.md](docs/PROTOKOL_BLE.md).
- Dwa połączenia naraz, np. licznik i telefon.
- 8-24 odczyty akcelerometru na obrót, zależnie od drgań na drodze. Na postoju 2 na sekundę.
- Pełny sen po 5 minutach bez ruchu i bez połączenia. Budzi go obrót koła.
- Aktualizacja przez Bluetooth, bez otwierania obudowy.
- Podgląd surowych danych na komputerze, z wykresami i nagrywaniem.

**ANT+ nie ma.** Fabryczny program nadaje też przez ANT+, ten tylko przez Bluetooth. Licznik, który zna wyłącznie ANT+, nie zobaczy czujnika.

![Podgląd czujnika na komputerze, dane przykładowe](docs/podglad.png)

## Co jest sprawdzone, a co nie

| Rzecz | Stan |
|---|---|
| Wersja S312: wgranie kablem, aktualizacja przez Bluetooth, odbiór prędkości w liczniku | działa na prawdziwym czujniku |
| Wersja 33: praca na postoju | sprawdzona na czujniku |
| Wersja 33: dłuższa jazda i sen powyżej 5 i 25 minut | jeszcze niesprawdzone na rowerze, tylko w testach na komputerze |
| Wersja S112 (całkiem bez ANT) | buduje się, **nigdy nie działała na prawdziwym czujniku** |
| Skrypt `wgraj_kablem.sh` w tej postaci | obraz się składa, samo wgranie robił wcześniejszy skrypt z tymi samymi poleceniami |
| Czas pracy na baterii | szacunek z pomiaru starszej wersji: ok. 500 h jazdy na CR2025 |

## Sprzęt

Sprawdzony egzemplarz ma w środku:

| Część | Szczegóły |
|---|---|
| Procesor | Nordic **nRF52810** QCAA (192 kB flash, 24 kB RAM) |
| Akcelerometr | I2C, adres 0x19, WHO_AM_I = 0x11, prawdopodobnie Silan SC7A20. SDA = P0.10, SCL = P0.09 |
| Dioda | P0.14 = zasilanie (0 = włączone), P0.05 = zielona, P0.06 = czerwona (0 = świeci) |
| Bateria | CR2025 |

**Sprawdź swój egzemplarz, zanim coś skasujesz.** W dokumentach FCC ten sam model ma procesor nRF52832, więc są co najmniej dwie odmiany płytki. Ten program był uruchamiany tylko na nRF52810.

## Którą wersję wybrać

Nordic dostarcza część radiową jako gotowy, zamknięty plik (SoftDevice). Są dwie możliwości:

| | **S312** (domyślna) | **S112** (`SD=s112`) |
|---|---|---|
| Sprawdzona na czujniku | tak | nie |
| Skąd plik | pobierasz sam od Garmina | jest w nRF5 SDK |
| Klucz licencyjny | potrzebny, także gdy nie używasz ANT | niepotrzebny |
| Użycie | z kluczem próbnym tylko niekomercyjne | według licencji Nordica |

Wybierz raz, przed pierwszym wgraniem. Przez Bluetooth wymienia się tylko sam program, więc późniejsza zmiana z S312 na S112 wymaga znowu kabla.

### Licencja S312 i klucz

S312 obsługuje Bluetooth i ANT, dlatego przy starcie wymaga klucza licencyjnego ANT, nawet jeśli program używa samego Bluetooth. Pliku S312 ani klucza **nie ma w tym repozytorium**, bo nie mogę ich rozpowszechniać.

1. Pobierz **S312 nRF52810 v6.1.1** ze strony https://developer.garmin.com/ant-program/nrf5-sdk/ i zaakceptuj warunki licencji.
2. Plik `ANT_s312_nrf52810_6.1.1.hex` skopiuj do folderu `firmware/`.
3. Pliki nagłówkowe S312 skopiuj do SDK: `components/softdevice/s312/headers/`.
4. W nagłówku `nrf_sdm.h` znajdź próbny klucz (*evaluation key*). Jest przeznaczony do użytku niekomercyjnego. Do produktu na sprzedaż trzeba mieć własny klucz.
5. Wpisz go w `firmware/lokalne.mk` (patrz niżej).

## Budowanie

Potrzebne na Linuksie:

- [nRF5 SDK 15.3.0](https://www.nordicsemi.com/Products/Development-software/nRF5-SDK) (59ac345),
- `arm-none-eabi-gcc` (sprawdzone z wersją 13.2.1), `make`, `gcc`,
- [nrfutil](https://www.nordicsemi.com/Products/Development-tools/nRF-Util) z dodatkiem: `nrfutil install nrf5sdk-tools`,
- Python 3 z pakietami: `pip install intelhex bleak`,
- biblioteka micro-ecc zbudowana w SDK: pobierz [micro-ecc](https://github.com/kmackay/micro-ecc) do `external/micro-ecc/micro-ecc`, potem uruchom `make` w `external/micro-ecc/nrf52nf_armgcc/armgcc`,
- OpenOCD i J-Link do pierwszego wgrania.

Ustawienia:

```
cp firmware/lokalne.mk.przyklad firmware/lokalne.mk
```

Wpisz w tym pliku ścieżkę do SDK i, dla wersji S312, klucz. Plik jest pomijany przez git.

Własne klucze do podpisywania aktualizacji, raz na początku:

```
firmware/nowe_klucze.sh
```

**Zrób kopię `firmware/klucze/prywatny.pem`.** Czujnik przyjmuje przez Bluetooth tylko programy podpisane tym kluczem. Bez niego zostaje otwieranie czujnika i kabel. Nikomu go nie dawaj.

Testy na komputerze, bez czujnika:

```
./testy.sh
```

Złożenie obrazu bez wgrywania:

```
firmware/zloz_calosc.sh              # S312
SD=s112 firmware/zloz_calosc.sh      # S112
```

## Pierwsze wgranie kablem

![Pola do programowania pod baterią](docs/pola_programowania.jpg)

1. Wyjmij baterię. Pod nią są cztery złote pola w kolumnie (na zdjęciu po lewej).
2. Znajdź miernikiem masę i plus baterii. To dwa **skrajne** pola. Nie zgaduj, odwrotne zasilanie może zniszczyć czujnik.
3. Dwa **środkowe** pola to SWDIO i SWCLK. Gdy programator nie widzi procesora, zamień je miejscami.
4. Podłącz J-Link: SWDIO, SWCLK, GND i VTref do plusa. J-Link EDU Mini nie zasila płytki, więc 3 V podaj z baterii na przewodach.
5. Uruchom:

```
firmware/wgraj_kablem.sh             # S312
SD=s112 firmware/wgraj_kablem.sh     # S112
```

Skrypt najpierw zbuduje program, a przed skasowaniem pamięci poprosi o wpisanie `TAK`.

![Czujnik podczas prób, z przylutowanymi przewodami](docs/czujnik_z_przewodami.jpg)

Po wgraniu czujnik przez ok. 20 s czeka na aktualizację jako `SPD70_DFU`, a potem zgłasza się jako `SPD70W`.

## Aktualizacja przez Bluetooth

```
firmware/zrob_paczke.sh 34
narzedzia/dfu.py firmware/paczki/spd70w_v34.zip
```

- Numer paczki nie może być niższy od tego, który jest już w czujniku. Aby wrócić do starszego kodu, spakuj go z wyższym numerem.
- Dla wersji S112 dodaj `SD=s112` przed `firmware/zrob_paczke.sh`. Plik ma wtedy w nazwie `_s112`.
- Gdy czujnika nie widać, wyjmij baterię na 5 s i włóż ją z powrotem. Przez ok. 20 s czeka wtedy na aktualizację.

## Narzędzia na komputer

| Polecenie | Do czego |
|---|---|
| `narzedzia/podglad.py` | wykresy na żywo w przeglądarce i nagrywanie |
| `narzedzia/podglad.py --demo` | to samo bez czujnika, na wymyślonej jeździe |
| `narzedzia/konsola.py info` | wersja programu, napięcie, liczba połączeń |
| `narzedzia/csc.py` | podgląd standardowego pomiaru prędkości |
| `narzedzia/dfu.py paczka.zip` | aktualizacja przez Bluetooth |

Napięcie w `info` to napięcie za stabilizatorem (ok. 1,86 V), a nie stan baterii.

Konsola i aktualizacja nie mają hasła. Każdy w zasięgu może połączyć się z czujnikiem i go zrestartować, ale programu bez Twojego klucza nie wgra.

## Układ plików

| Folder | Zawartość |
|---|---|
| `firmware/aplikacja` | program czujnika; liczenie obrotów jest w `obroty.c` |
| `firmware/aplikacja/testy` | testy uruchamiane na komputerze |
| `firmware/bootloader` | część odpowiedzialna za aktualizację przez Bluetooth |
| `narzedzia` | programy na komputer |
| `docs` | opis protokołu i zdjęcia |

## Licencja

Mój kod jest na licencji MIT, patrz [LICENSE](LICENSE).

Pliki z nagłówkiem Nordic Semiconductor (cały `firmware/bootloader` oraz `sdk_config.h`) pochodzą z nRF5 SDK i pozostają na licencji Nordica zapisanej w tych plikach. Pozwala ona między innymi używać ich tylko z układami Nordica. SoftDevice S312 i S112 mają własne licencje.

Nazwy iGPSPORT, Garmin, ANT+ i Nordic należą do ich właścicieli.
