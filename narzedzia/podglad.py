#!/usr/bin/env python3
# Podglad czujnika SPD70W na PC: Bluetooth -> wykresy w przegladarce, nagrywanie, symulacja algorytmu.
#
# Uzycie:
#   podglad.py                 polacz z czujnikiem SPD70W i otworz okno (http://127.0.0.1:8770)
#   podglad.py --demo          bez czujnika: udawana jazda z dziurami przez prawdziwy kod czujnika
#   podglad.py --odtworz PLIK  odtworz nagranie (nagrania/podglad_*.jsonl) - algorytm z obroty.c liczy od nowa
#   podglad.py --licz PLIK     bez okna: ile obrotow policzyl czujnik, a ile obecny obroty.c (do poprawiania)
#   --bez-okna                 nie otwieraj przegladarki
#   --tempo N                  przy --odtworz: N razy szybciej
#   --czujnik NAZWA|ADRES zamiast SPD70W: dowolny czujnik BLE (w oknie: przycisk "wybierz czujnik";)
#   --port N inny port okna (kilka nagran naraz, kazde w swojej karcie)
# Aktualizacja czujnika: przycisk "aktualizuj" w oknie albo polecenie "@wgraj [paczka.zip]"
# (curl --data-raw @wgraj http://127.0.0.1:8770/polecenie) - najnowsza firmware/paczki/spd70w_vN.zip przez
# polaczenie okna; po kazdym polaczeniu okno samo pyta o wersje (info). Osobny dfu.py tylko bez okna.
# Znacznik do analizy: w konsoli okna tekst od "#" (np. "# uderzenia w opone") - trafia tylko do nagrania.
# Nagrywanie: tylko miedzy przyciskami "nagrywaj" / "zakoncz" w oknie - kazde
# nagranie osobny plik nagrania/podglad_DATA_NAZWA.jsonl (ramki szesnastkowo + czas PC). Poza nagraniem czujnik
# wysyla tylko stan (tryb 1, malo danych); nagrywanie wlacza surowe probki (tryb 3) i po zakonczeniu wraca.
# Logika (dekoder, symulacja, demo): podglad_dekoder.py. Wyglad: podglad.html.
import asyncio, collections, json, os, signal, subprocess, sys, time, webbrowser
import podglad_dekoder as dek
import ble_czujniki as bc

PORT = 8770
NAZWA = "SPD70W"
RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"
TU = os.path.dirname(os.path.abspath(__file__))
NAGR = os.path.join(TU, "..", "nagrania")


class Podglad:
    def __init__(self):
        self.klienci = set()          # kolejki otwartych okien (SSE)
        self.dek = dek.Dekoder()
        self.lib = dek.biblioteka()
        self.sym = dek.Symulacja(self.lib)
        self.tryb = "1"               # tryb po polaczeniu: sam stan; nagrywanie przelacza na 3
        self.prog = ""
        self.status = "start"
        self.zrodlo = "czujnik"
        self.tempo = 1.0   # okno musi znac tempo odtwarzania, inaczej obraz szarpie
        self.plik = None
        self.wyslij_do = None         # funkcja async wysylajaca polecenie do czujnika/demo
        self.n_ramek = 0
        self.teksty = collections.deque(maxlen=100)   # konsola dla okna otwartego pozniej
        # cel None = SPD70W (pelny podglad), inaczej adres albo nazwa dowolnego czujnika BLE
        self.cel = None
        self.zmiana = asyncio.Event()  # uzytkownik wybral inne urzadzenie
        self.skan = asyncio.Lock()     # BlueZ: jeden skan naraz w programie
        self.widoczne = {}
        self.t0 = time.monotonic()
        self.wstrzymaj = False        # aktualizacja w toku - nie lacz sie ponownie z czujnikiem

    # ---- do okien ----
    def nadaj(self, zd):
        if zd.get("typ") == "tekst":
            self.teksty.append(zd)
        s = "data: " + json.dumps(zd, separators=(",", ":")) + "\n\n"
        for q in list(self.klienci):
            if q.qsize() < 5000:
                q.put_nowait(s)

    def ustaw_status(self, s):
        self.status = s
        print(s, flush=True)
        self.nadaj({"typ": "status", "s": s, "zrodlo": self.zrodlo, "tryb": self.tryb,
                    "plik": os.path.basename(self.plik.name) if self.plik else "",
                    "nagr": bool(self.plik), "t_nagr": getattr(self, "t_nagr", 0),
                    "tempo": self.tempo})

    # ---- dane z czujnika ----
    def ramka(self, b, pc=None, zapisz=True):
        self.n_ramek += 1
        if zapisz and self.plik:
            self.plik.write(json.dumps({"pc": round(pc or time.time(), 3), "r": bytes(b).hex()}) + "\n")
        for zd in self.dek.ramka(bytes(b)):
            if zd["typ"] == "probki":
                sym = []
                for t, x, y, z, f in zd["p"]:
                    s = self.sym.probka(t, x, z)
                    if s:
                        sym.append([t, s["kat"], s["obroty"], s["cx"], s["cz"], s["zm"], s["t_zdarz"]])
                zd["sym"] = sym
            self.nadaj(zd)

    def nowy_plik(self, opis):
        os.makedirs(NAGR, exist_ok=True)
        if self.plik:
            self.plik.close()
        self.plik = open(os.path.join(NAGR, time.strftime("podglad_%Y%m%d_%H%M%S") + f"_{opis}.jsonl"), "a", buffering=1)
        self.t_nagr = time.time()

    async def nagrywanie(self, start, nazwa=""):
        if start:
            if self.plik:
                return
            opis = "".join(c if c.isalnum() or c in "-_" else "_" for c in nazwa.strip())[:40] or self.zrodlo
            self.tryb_przed = self.tryb
            self.nowy_plik(opis)
            if self.cel is None and self.tryb != "3":
                await self.polecenie("pod 3" + (f" {self.prog}" if self.prog else ""))
            self.ustaw_status("nagrywam")
        elif self.plik:
            nazwa = self.plik.name
            self.plik.close(); self.plik = None
            if self.cel is None and getattr(self, "tryb_przed", "3") != "3":
                await self.polecenie(f"pod {self.tryb_przed}")
            self.ustaw_status(f"zapisano {os.path.basename(nazwa)} ({time.time() - self.t_nagr:.0f} s)")

    def notatka(self, zd):
        if self.plik:
            self.plik.write(json.dumps({"pc": round(time.time(), 3), **zd}) + "\n")

    async def polecenie(self, s):
        s = s.strip()
        if not s:
            return
        if s.startswith("@wgraj"):
            a = s.split(maxsplit=1)
            self.zad_wgraj = asyncio.create_task(self.wgraj(a[1] if len(a) > 1 else None))   # w tle: okno odpowiada dalej
            return
        if s.startswith("@nagraj"):
            a = s.split(maxsplit=2)
            await self.nagrywanie(len(a) > 1 and a[1] == "start", a[2] if len(a) > 2 else "")
            return
        if s.startswith("#"):
            # znacznik do analizy ("# uderzenia w opone") - tylko do nagrania i okna
            self.notatka({"znacznik": s[1:].strip()})
            self.nadaj({"typ": "znacznik", "s": s[1:].strip(), "t": self.dek.baza})
            return
        if s == "@szukaj":
            self.nadaj_liste()
            if not self.skan.locked():
                self.zad_skan = asyncio.create_task(self.szukaj(None, 10))
            return
        if s.startswith("@polacz"):
            await self.wybierz(s[7:].strip())
            return
        if self.cel is not None:
            return self.nadaj({"typ": "tekst", "s": "polecenia dzialaja tylko z SPD70W (tu: # znacznik do nagrania)\n"})
        a = s.split()
        if a[0] == "pod" and len(a) >= 2:
            self.tryb = a[1]
            self.prog = a[2] if len(a) > 2 else ""
        self.notatka({"pol": s})
        self.nadaj({"typ": "tekst", "s": "> " + s + "\n"})
        if self.wyslij_do:
            try:
                await self.wyslij_do(s)
            except Exception as e:
                self.nadaj({"typ": "tekst", "s": f"(nie wyslano: {e})\n"})
        else:
            self.nadaj({"typ": "tekst", "s": "(brak polaczenia)\n"})

    async def wgraj(self, plik=None):
        """Aktualizacja czujnika przez polaczenie okna (przycisk "aktualizuj", polecenie @wgraj [paczka.zip]).
        Osobny dfu.py walczyl z oknem o jedyne polaczenie BLE czujnika.
        Okno samo wysyla "dfu", nie laczy sie ponownie, az paczka wejdzie, potem laczy sie i pyta o wersje."""
        import glob, re
        import dfu
        t = lambda s: self.nadaj({"typ": "tekst", "s": s + "\n"})
        if not plik:
            # tylko zwykle paczki - "_powrot" i "_s112" wywracaly wybor najnowszej
            pk = [f for f in glob.glob(os.path.join(TU, "..", "firmware", "paczki", "spd70w_v*.zip")) if re.search(r"_v\d+\.zip$", f)]
            if not pk:
                return t("brak paczek w firmware/paczki")
            plik = max(pk, key=lambda f: int(re.search(r"_v(\d+)\.zip$", f).group(1)))
        if self.zrodlo != "czujnik" or not self.wyslij_do:
            return t("aktualizacja: brak polaczenia z czujnikiem")
        if self.wstrzymaj:
            return t("aktualizacja juz trwa")
        if self.plik:
            await self.nagrywanie(False)
        self.wstrzymaj = True
        try:
            t(f"AKTUALIZACJA: {os.path.basename(plik)}")
            try:
                await self.wyslij_do("dfu")   # czujnik odpowiada i sam sie rozlacza (restart w bootloader)
            except Exception:
                pass
            await dfu.wyslij_do_bootloadera(plik, t, 30)
            t("czujnik uruchamia nowa wersje - lacze ponownie i pytam o wersje")
        except Exception as e:
            t(f"AKTUALIZACJA NIEUDANA: {e}")
        finally:
            self.wstrzymaj = False

    def pod_polecenie(self):
        return f"pod {self.tryb}" + (f" {self.prog}" if self.prog else "")

    # ---- dowolny czujnik BLE ----
    def nadaj_liste(self, koniec=False):
        l = sorted(self.widoczne.values(), key=lambda w: (not w["rodzaj"], not w["nazwa"], -w["sygnal"]))
        self.nadaj({"typ": "lista", "l": l, "cel": self.cel or NAZWA, "szuka": not koniec})

    async def szukaj(self, szukany, czas):
        """Skan: odswieza liste widocznych, konczy sie od razu po znalezieniu szukanego (nazwa albo adres)."""
        from bleak import BleakScanner
        async with self.skan:
            znal = asyncio.get_running_loop().create_future(); ost = 0; teraz = {}

            def cb(d, r):
                nonlocal ost
                nazwa = r.local_name or ""
                teraz[d.address] = self.widoczne[d.address] = {"adres": d.address, "nazwa": nazwa, "sygnal": r.rssi, "rodzaj": bc.rodzaj(r.service_uuids, nazwa)}
                if szukany and szukany in (nazwa, d.address) and not znal.done():
                    znal.set_result(d)
                if time.monotonic() - ost > 0.7:
                    ost = time.monotonic(); self.nadaj_liste()
            async with BleakScanner(cb):
                await asyncio.wait([znal], timeout=czas)
            if not znal.done():
                self.widoczne = teraz          # pelny skan - znikaja te, ktorych juz nie slychac
            self.nadaj_liste(koniec=True)
            return znal.result() if znal.done() else None

    async def wybierz(self, kogo):
        if self.zrodlo not in ("czujnik", "inny"):
            return self.nadaj({"typ": "tekst", "s": "wybor czujnika dziala tylko na zywo, nie przy nagraniu\n"})
        if self.wstrzymaj:
            return self.nadaj({"typ": "tekst", "s": "trwa aktualizacja czujnika - wybierz po niej\n"})
        if self.plik:
            await self.nagrywanie(False)
        spd = not kogo or kogo == NAZWA or self.widoczne.get(kogo, {}).get("nazwa") == NAZWA
        self.cel = None if spd else kogo
        self.zrodlo = "czujnik" if spd else "inny"
        self.zmiana.set()
        self.nadaj({"typ": "nowe"})            # okno czysci wykresy poprzedniego czujnika

    def inna_ramka(self, uuid, b, zapisz=True):
        """Wiadomosc z dowolnego czujnika: znane wartosci do okna, nieznane szesnastkowo do konsoli (najwyzej 4/s)."""
        self.n_ramek += 1
        if zapisz and self.plik:
            self.plik.write(json.dumps({"pc": round(time.time(), 3), "u": bc.krotki(uuid), "r": bytes(b).hex()}) + "\n")
        t = time.monotonic() - self.t0
        w = self.std.wiadomosc(uuid, b, t)
        if w is None:
            if t - getattr(self, "t_sur", -1) > 0.25:
                self.t_sur = t; self.nadaj({"typ": "tekst", "s": f"{bc.krotki(uuid)[:8]}: {bytes(b).hex(' ')}\n"})
        elif w:
            self.nadaj({"typ": "inne", "t": round(t, 3), "w": w})

    async def uruchom_inny(self, c):
        self.std = bc.Czujnik(); ile = 0
        for usl in c.services:
            for ch in usl.characteristics:
                if bc.krotki(ch.uuid) == "2a19" and "read" in ch.properties:
                    try: self.inna_ramka(ch.uuid, await c.read_gatt_char(ch))
                    except Exception: pass
                if bc.krotki(ch.uuid) == "2a05" or not {"notify", "indicate"} & set(ch.properties):
                    continue
                try:
                    await c.start_notify(ch, lambda h, d, u=ch.uuid: self.zmiana.is_set() or self.inna_ramka(u, d)); ile += 1
                except Exception as e:
                    self.nadaj({"typ": "tekst", "s": f"{bc.krotki(ch.uuid)[:8]}: nie daje danych ({type(e).__name__})\n"})
        if not ile:
            self.nadaj({"typ": "tekst", "s": "to urzadzenie nie wysyla zadnych danych bez wlasnej aplikacji albo parowania\n"})

    # ---- zrodla ----
    async def czujnik(self):
        from bleak import BleakClient
        while True:
            self.wyslij_do = None
            while self.wstrzymaj:
                await asyncio.sleep(0.5)
            self.zmiana.clear(); cel = self.cel; kto = cel or NAZWA
            opis = self.widoczne.get(kto, {}).get("nazwa") or kto
            self.ustaw_status("szukam SPD70W... (jesli spi: zakrec kolem)" if not cel else f"szukam {opis}...")
            try:
                dev = await self.szukaj(kto, 10)
            except Exception as e:
                self.ustaw_status(f"Bluetooth: {e}")
                await asyncio.sleep(3)
                continue
            if self.zmiana.is_set():
                continue
            if not dev:
                self.zwolnij_stare(opis)
                continue
            rozl = asyncio.Event()
            c = BleakClient(dev, timeout=20, disconnected_callback=lambda _c: rozl.set())
            try:
                await c.connect()
                if cel:
                    await self.uruchom_inny(c)
                else:
                    self.dek = dek.Dekoder()          # nowy czas bazowy po polaczeniu
                    # po wyborze innego czujnika spoznione wiadomosci starego odpadaja (zostawialy puste wykresy)
                    await c.start_notify(TX, lambda h, d: self.zmiana.is_set() or self.ramka(d))

                    async def wyslij(s, c=c):
                        await c.write_gatt_char(RX, s.encode(), response=True)
                    self.wyslij_do = wyslij
                self.ustaw_status(f"polaczono z {opis if cel else dev.address}")
                if not cel:
                    await self.polecenie(self.pod_polecenie())
                    await self.polecenie("info")      # wersja programu czujnika widoczna po kazdym polaczeniu
                zad = [asyncio.create_task(x.wait()) for x in (rozl, self.zmiana)]
                try:
                    await asyncio.wait(zad, return_when=asyncio.FIRST_COMPLETED)
                finally:
                    for x in zad:
                        x.cancel()
                    self.wyslij_do = None
                    if c.is_connected:
                        await c.disconnect()
                if not self.zmiana.is_set():
                    self.ustaw_status("rozlaczono - lacze ponownie")
            except Exception as e:
                self.ustaw_status(f"blad polaczenia: {type(e).__name__} {e}")
                try:
                    await c.disconnect()
                except Exception:
                    pass
                await asyncio.sleep(2)

    def zwolnij_stare(self, nazwa=NAZWA):
        """Po zamknieciu programu BlueZ potrafi trzymac polaczenie z czujnikiem (Connected: yes).
        Czujnik ma tylko 1 polaczenie, wiec przestaje sie ogaszac i nikt go nie widzi - zwalniamy je."""
        try:
            wyn = subprocess.run(["bluetoothctl", "devices", "Connected"], capture_output=True, text=True, timeout=5).stdout
        except Exception:
            return
        for l in wyn.splitlines():
            cz = l.split(maxsplit=2)
            if len(cz) == 3 and cz[2].strip() == nazwa:
                self.ustaw_status(f"system trzyma stare polaczenie z {cz[1]} - zwalniam")
                subprocess.run(["bluetoothctl", "disconnect", cz[1]], capture_output=True, timeout=10)

    async def demo(self):
        dm = dek.Demo(self.lib)

        async def wyslij(s):
            self.ramka(dm.polecenie(s).encode())
        self.wyslij_do = wyslij
        self.ustaw_status("DEMO: udawana jazda z dziurami (bez czujnika)")
        await self.polecenie(self.pod_polecenie())
        t0 = time.monotonic()
        while True:
            for r in dm.krok():
                self.ramka(r)
            if dm.t % 32 == 0:
                self.nadaj({"typ": "demo", "prawdziwe": round(dm.obr_prawdziwe, 2)})
            await asyncio.sleep(max(0, t0 + dm.t / dek.TYKN - time.monotonic()))

    async def odtworz(self, plik, tempo=1.0):
        self.tempo = tempo
        self.ustaw_status(f"odtwarzam {os.path.basename(plik)}")
        self.std = bc.Czujnik()
        await asyncio.sleep(1.5)              # okno zdazy sie podlaczyc
        pc0 = t0 = None
        with open(plik) as f:
            for linia in f:
                try:
                    w = json.loads(linia)
                except ValueError:
                    continue
                if pc0 is None:
                    pc0, t0 = w["pc"], time.monotonic()
                await asyncio.sleep(max(0, t0 + (w["pc"] - pc0) / tempo - time.monotonic()))
                if "u" in w:                  # nagranie innego czujnika
                    if self.zrodlo != "inny":
                        self.zrodlo = "inny"; self.ustaw_status(self.status)
                    self.inna_ramka(w["u"] if len(w["u"]) > 4 else "0000" + w["u"] + bc.OGON, bytes.fromhex(w["r"]), zapisz=False)
                elif "r" in w:
                    self.ramka(bytes.fromhex(w["r"]), zapisz=False)
                elif "znacznik" in w:
                    self.nadaj({"typ": "znacznik", "s": w["znacznik"], "t": self.dek.baza})
                elif "pol" in w:
                    self.nadaj({"typ": "tekst", "s": "> " + w["pol"] + "\n"})
        self.ustaw_status("koniec nagrania")

    # ---- serwer okna (HTTP + SSE, bez dodatkowych bibliotek) ----
    async def http(self, r, w):
        try:
            glowa = await r.readuntil(b"\r\n\r\n")
            linia = glowa.split(b"\r\n")[0].decode()
            met, sciezka = linia.split()[:2]
            dl = 0
            for l in glowa.split(b"\r\n")[1:]:
                if l.lower().startswith(b"content-length:"):
                    dl = int(l.split(b":")[1])
            cialo = await r.readexactly(dl) if dl else b""
            if sciezka == "/" or sciezka.startswith("/?"):
                html = open(os.path.join(TU, "podglad.html"), "rb").read()
                w.write(b"HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nCache-Control: no-store\r\n"
                        b"Content-Length: " + str(len(html)).encode() + b"\r\n\r\n" + html)
            elif sciezka == "/strumien":
                w.write(b"HTTP/1.1 200 OK\r\nContent-Type: text/event-stream\r\nCache-Control: no-store\r\n\r\n")
                q = asyncio.Queue()
                self.klienci.add(q)
                for zd in self.teksty:
                    q.put_nowait("data: " + json.dumps(zd) + "\n\n")
                self.ustaw_status(self.status)
                try:
                    while True:
                        s = await q.get()
                        w.write(s.encode())
                        await w.drain()
                finally:
                    self.klienci.discard(q)
            elif sciezka == "/polecenie" and met == "POST":
                await self.polecenie(cialo.decode("utf-8", "replace"))
                w.write(b"HTTP/1.1 204 No Content\r\n\r\n")
            else:
                w.write(b"HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n")
            await w.drain()
        except (ConnectionError, asyncio.IncompleteReadError, ValueError):
            pass
        finally:
            try:
                w.close()
            except Exception:
                pass


def licz(plik):
    """Bez okna: nagranie przez obecny obroty.c - do poprawiania algorytmu."""
    d, s = dek.Dekoder(), dek.Symulacja()
    stan = sim = None
    n_pr = n_ws = 0
    for linia in open(plik):
        w = json.loads(linia)
        if "r" not in w:
            continue
        for zd in d.ramka(bytes.fromhex(w["r"])):
            if zd["typ"] == "stan":
                stan = stan or zd
                ost = zd
            elif zd["typ"] == "probki":
                for t, x, y, z, f in zd["p"]:
                    n_pr += 1
                    n_ws += f & 1
                    sim = s.probka(t, x, z) or sim
    if not stan:
        sys.exit("brak ramek stanu w nagraniu")
    print(f"probek {n_pr}, wstrzasow {n_ws}, luk {d.n_luk}")
    print(f"czujnik: obroty {ost['obroty'] - stan['obroty']} (od {stan['obroty']} do {ost['obroty']})")
    if sim:
        print(f"obroty.c na PC: {sim['obroty']} (liczy od zera, od pierwszej probki)")


def main():
    global PORT
    a = sys.argv[1:]
    if "--port" in a:
        PORT = int(a[a.index("--port") + 1])
    if "--licz" in a:
        return licz(a[a.index("--licz") + 1])
    p = Podglad()

    async def start():
        try:
            serw = await asyncio.start_server(p.http, "127.0.0.1", PORT)
        except OSError:
            print(f"Podglad juz dziala - otwieram okno http://127.0.0.1:{PORT}")
            webbrowser.open(f"http://127.0.0.1:{PORT}")
            return
        if "--odtworz" in a:
            p.zrodlo = "nagranie"
            zad = p.odtworz(a[a.index("--odtworz") + 1], float(a[a.index("--tempo") + 1]) if "--tempo" in a else 1.0)
        elif "--demo" in a:
            p.zrodlo = "demo"
            zad = p.demo()
        else:
            if "--czujnik" in a:
                await p.wybierz(a[a.index("--czujnik") + 1])
            zad = p.czujnik()
        print(f"Okno: http://127.0.0.1:{PORT}", flush=True)
        if "--bez-okna" not in a:
            webbrowser.open(f"http://127.0.0.1:{PORT}")
        # zamkniecie (Ctrl+C, kill) - wyjscie przez KeyboardInterrupt, bleak rozlacza sie w finally
        signal.signal(signal.SIGTERM, lambda *_: (_ for _ in ()).throw(KeyboardInterrupt()))
        async with serw:
            await asyncio.gather(serw.serve_forever(), zad)

    try:
        asyncio.run(start())
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
