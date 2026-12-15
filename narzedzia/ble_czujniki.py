# Standardowe czujniki BLE (tetno, predkosc/kadencja, moc, trenazer, bieg, bateria) - sama logika, bez Bluetootha i okna.
# Testy: test_ble_czujniki.py.
# Predkosc kola podawana w OBROTACH NA SEKUNDE (jednostka "obr/s kola"): km/h liczy okno z obwodu wpisanego przez uzytkownika.
KOLO = "obr/s kola"
OGON = "-0000-1000-8000-00805f9b34fb"
NUS = "6e400001-b5a3-f393-e0a9-e50e24dcca9e"
RODZAJE = {"180d": "tetno", "1816": "predkosc / kadencja", "1818": "moc", "1826": "trenazer", "1814": "bieg", "1809": "temperatura"}
CISZA = 3.0          # s bez nowego obrotu = kolo/korba stoi


def krotki(uuid):
    """0000180d-0000-... -> 180d; wlasny UUID producenta zostaje caly"""
    u = str(uuid).lower()
    return u[4:8] if u.endswith(OGON) and u.startswith("0000") else u


def rodzaj(uslugi, nazwa=""):
    if nazwa == "SPD70W":
        return "czujnik SPD70W"
    return ", ".join(RODZAJE[k] for k in map(krotki, uslugi) if k in RODZAJE)


class _Obroty:
    """tempo (na s) z pary licznik + czas zdarzenia; ta sama para = brak nowego obrotu"""

    def __init__(self, bity, hz):
        self.maska, self.hz, self.pop, self.t, self.v = (1 << bity) - 1, hz, None, 0.0, 0.0

    def nowe(self, n, czas, teraz):
        p = self.pop
        if p is None or (n, czas) != p:
            self.pop = (n, czas)
            if p is not None:
                dn, dt = (n - p[0]) & self.maska, (czas - p[1]) & 0xFFFF
                # sam nowy czas bez obrotu = zatrzymanie (SPD70W); ogromny skok = czujnik zaczal liczyc od nowa
                self.v = dn * self.hz / dt if 0 < dn < 1000 and dt else 0.0
                if self.v > 40:
                    self.v = 0.0
            self.t = teraz
        elif teraz - self.t > CISZA:
            self.v = 0.0
        return self.v


class _Czytnik:
    def __init__(self, b): self.b, self.i = b, 0

    def __call__(self, n, znak=False):
        if self.i + n > len(self.b):
            raise ValueError("za krotka wiadomosc")
        self.i += n
        return int.from_bytes(self.b[self.i - n:self.i], "little", signed=znak)


class Czujnik:
    """wiadomosc(uuid, dane, teraz) -> [(nazwa, wartosc, jednostka)]; None = nieznana charakterystyka, [] = zla albo pusta"""

    def __init__(self):
        self.kolo, self.korba = _Obroty(32, 1024), _Obroty(16, 1024)
        self.kolo_moc, self.korba_moc = _Obroty(32, 2048), _Obroty(16, 1024)

    def wiadomosc(self, uuid, dane, teraz):
        f = {"2a37": self._tetno, "2a5b": self._csc, "2a63": self._moc, "2ad2": self._trenazer, "2a53": self._bieg, "2a19": self._bateria}.get(krotki(uuid))
        if not f:
            return None
        try:
            return f(_Czytnik(bytes(dane)), teraz)
        except ValueError:
            return []

    def _tetno(self, c, _):
        f = c(1); w = [("tetno", c(2 if f & 1 else 1), "ud/min")]
        if f & 8:
            c(2)
        if f & 16:
            w.append(("odstep RR", round(c(2) / 1.024), "ms"))
        return w

    def _csc(self, c, t):
        f = c(1); w = []
        if f & 1:
            n = c(4); w.append(("predkosc", self.kolo.nowe(n, c(2), t), KOLO))
        if f & 2:
            n = c(2); w.append(("kadencja", self.korba.nowe(n, c(2), t) * 60, "obr/min"))
        return w

    def _moc(self, c, t):
        f = c(2); w = [("moc", c(2, True), "W")]
        if f & 1:
            w.append(("udzial nogi" + (" lewej" if f & 2 else ""), c(1) / 2, "%"))
        if f & 4:
            c(2)
        if f & 16:
            n = c(4); w.append(("predkosc", self.kolo_moc.nowe(n, c(2), t), KOLO))
        if f & 32:
            n = c(2); w.append(("kadencja", self.korba_moc.nowe(n, c(2), t) * 60, "obr/min"))
        return w

    def _trenazer(self, c, _):
        f = c(2); w = []
        if not f & 1: w.append(("predkosc", c(2) / 100, "km/h"))
        if f & 2: c(2)
        if f & 4: w.append(("kadencja", c(2) / 2, "obr/min"))
        if f & 8: c(2)
        if f & 16: c(3)
        if f & 32: w.append(("opor", c(2, True), ""))
        if f & 64: w.append(("moc", c(2, True), "W"))
        if f & 128: c(2, True)
        if f & 256: c(2); c(2); c(1)
        if f & 512:
            w.append(("tetno", c(1), "ud/min"))
        return w

    def _bieg(self, c, _):
        c(1); return [("predkosc", c(2) / 256 * 3.6, "km/h"), ("kadencja", c(1), "krokow/min")]

    def _bateria(self, c, _):
        return [("bateria", c(1), "%")]
