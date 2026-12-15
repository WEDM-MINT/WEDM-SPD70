#!/usr/bin/env python3
# Podglad SPD70W - logika bez Bluetootha i bez okna: dekodowanie ramek, czas probek, symulacja algorytmu
# czujnika na PC (ten sam kod C: firmware/aplikacja/obroty.c i podglad.c przez ctypes), jazda demo.
# Format ramek: firmware/aplikacja/podglad.h. Testy: narzedzia/test_dekoder.py.
import ctypes, math, os, random, subprocess

TYKN = 256                      # tykniec zegara na sekunde W TYM PLIKU I W NARZEDZIACH. Czujnik ma zegar
                                # 256 Hz (bit 3 bajtu [1] ramki stanu); starsze programy 32 Hz - dekoder mnozy ich czas x8, wiec
                                # stare nagrania daja probki co 8 tykniec i dalej sie odtwarzaja
SUR, STAN = 0xA1, 0xA2
TU = os.path.dirname(os.path.abspath(__file__))
FW = os.path.join(TU, "..", "firmware", "aplikacja")


def _s12(v):
    return v - 4096 if v & 0x800 else v


def _i32(b, o):
    return int.from_bytes(b[o:o + 4], "little", signed=True)


def _u32(b, o):
    return int.from_bytes(b[o:o + 4], "little")


def _i16(b, o):
    return int.from_bytes(b[o:o + 2], "little", signed=True)


def dekoduj_stan(b):
    f = b[1]
    return {"typ": "stan", "jedzie": f & 1, "start": (f >> 1) & 1, "kand": (f >> 2) & 1,
            "nowy": (f >> 3) & 1, "z_start": (f >> 4) & 1, "z_obrot": (f >> 5) & 1, "z_stop": (f >> 6) & 1, "z_wstrzas": f >> 7,
            "tyk": _u32(b, 2), "kat": _i32(b, 6), "obroty": _u32(b, 10),
            "okres": int.from_bytes(b[14:16], "little"), "cx": _i16(b, 16), "cz": _i16(b, 18)}


def dekoduj_surowe(b):
    """-> (luka, [(tyk_mlodszy_bajt, x, y, z, flagi)], bity 8-12 tykniecia 1. probki ) ; x y z w mg, flagi: 1 wstrzas, 2 zdarzenie algorytmu"""
    n = b[1] & 3
    bity = int.from_bytes(b[5:19], "little")
    p = []
    for i in range(n):
        v = [_s12((bity >> (12 * (3 * i + k))) & 0xFFF) * 8 for k in range(3)]
        p.append((b[2 + i], v[0], v[1], v[2], (b[19] >> (2 * i)) & 3))
    return bool(b[1] & 4), p, b[1] >> 3


class Dekoder:
    """Ramki z czujnika -> zdarzenia dla okna. Czas probek (mlodszy bajt) odtwarzany z ostatniej ramki stanu."""

    def __init__(self):
        self.baza = None        # tykniecie (256 Hz) z ostatniej ramki stanu
        self.czeka = []         # ramki surowe sprzed pierwszej ramki stanu
        self.n_luk = 0
        self.mn = 8             # tykniec 256 Hz na tykniecie czujnika (8 = zegar 32 Hz, 1 = 256 Hz); z ramki stanu
        self.t_pop = None       # czas (tykniecia czujnika) poprzedniej probki - mlodszy bajt rozwijamy wzgledem niej

    def _pelny(self, lo, hi=None):
        """mlodszy bajt tykniecia czujnika -> pelny czas w tykniecich czujnika. hi (1. probka ramki) = bity 8-12:
        okno +-16 s wokol ostatniego stanu; bez hi (kolejne probki ramki) - wzgledem poprzedniej probki / stanu"""
        b = self.baza // self.mn
        if hi is not None:
            d = (((hi << 8) | lo) - b) & 0x1FFF
            return b + (d - 0x2000 if d >= 0x1000 else d)
        if self.t_pop is not None and self.mn == 1:
            return self.t_pop + ((lo - self.t_pop) & 0xFF)       # probki w kolejnosci, odstep < 1 s
        d = (lo - b) & 0xFF
        if d > 64:              # probki z bufora sa starsze od stanu (do 6 s), nowsze najwyzej o kilka tykniec
            d -= 256
        return b + d

    def ramka(self, b):
        """bajty powiadomienia -> lista zdarzen (slowniki)"""
        if not b:
            return []
        if b[0] < 0x80:
            return [{"typ": "tekst", "s": b.decode("utf-8", "replace")}]
        if len(b) < 20:
            return [{"typ": "blad", "s": f"krotka ramka {b.hex()}"}]
        if b[0] == STAN:
            s = dekoduj_stan(b)
            self.mn = 1 if s["nowy"] else 8
            self.baza = s["tyk"] * self.mn
            s["tyk"] = self.baza
            wyn = [s]
            czeka, self.czeka = self.czeka, []
            for c in czeka:
                wyn += self.ramka(c)
            return wyn
        if b[0] == SUR:
            if self.baza is None:
                self.czeka.append(bytes(b))
                return []
            luka, pr, hi = dekoduj_surowe(b)
            wyn = []
            if luka:
                self.n_luk += 1
                wyn.append({"typ": "luka"})
            p = []
            for i, (lo, x, y, z, f) in enumerate(pr):
                self.t_pop = self._pelny(lo, hi if i == 0 and self.mn == 1 else None)
                p.append([self.t_pop * self.mn, x, y, z, f])
            wyn.append({"typ": "probki", "p": p})
            return wyn
        return [{"typ": "blad", "s": f"nieznana ramka {b.hex()}"}]


# ---------- kod czujnika na PC ----------
def biblioteka():
    """Buduje (gdy zrodla nowsze) i laduje _build/libspd.so z obroty.c + podglad.c - ten sam kod co w czujniku."""
    zr = [os.path.join(FW, f) for f in ("obroty.c", "podglad.c")] + [os.path.join(TU, "sym_spd.c")]
    wyj = os.path.join(TU, "_build", "libspd.so")
    nag = [os.path.join(FW, f) for f in ("obroty.h", "podglad.h")]
    if not os.path.exists(wyj) or max(os.path.getmtime(f) for f in zr + nag) > os.path.getmtime(wyj):
        os.makedirs(os.path.dirname(wyj), exist_ok=True)
        subprocess.run(["gcc", "-O2", "-shared", "-fPIC", "-I", FW, "-o", wyj] + zr, check=True)
    lib = ctypes.CDLL(wyj)
    lib.sym_rozm_obr.restype = ctypes.c_int
    lib.sym_rozm_pod.restype = ctypes.c_int
    lib.obroty_probka.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_uint32]
    lib.podglad_probka.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_uint32, ctypes.c_int]
    lib.podglad_ramka.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint32, ctypes.c_void_p]
    lib.podglad_tryb.argtypes = [ctypes.c_void_p, ctypes.c_uint8, ctypes.c_int16]
    lib.sym_stan.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    lib.sym_odstep.argtypes = [ctypes.c_void_p, ctypes.c_uint32]
    lib.sym_odstep.restype = ctypes.c_uint32
    return lib


class Symulacja:
    """Algorytm liczenia obrotow (obroty.c) na probkach z czujnika - porownanie z tym, co policzyl czujnik.
    Po zmianie obroty.c wystarczy uruchomic podglad jeszcze raz (biblioteka buduje sie sama)."""

    def __init__(self, lib=None):
        self.lib = lib or biblioteka()
        self.o = ctypes.create_string_buffer(self.lib.sym_rozm_obr())
        self.lib.obroty_init(self.o)
        self.wy = (ctypes.c_int32 * 8)()
        self.ost_t = None

    def probka(self, t, x, z):
        if self.ost_t is not None and t <= self.ost_t:
            return None             # dubel / cofniety czas (np. drugie okno zdarzenia) - pomijamy
        self.ost_t = t
        zm = self.lib.obroty_probka(self.o, x, z, t & 0xFFFFFFFF)
        self.lib.sym_stan(self.o, self.wy)
        w = self.wy
        return {"zm": zm, "kat": w[0], "obroty": w[1] & 0xFFFFFFFF, "jedzie": w[2], "okres": w[3], "cx": w[4], "cz": w[5], "t_zdarz": w[7] & 0xFFFFFFFF}


class Demo:
    """Udawany czujnik: kolo z sila odsrodkowa, szum drogi i wstrzasy (dziury), przepuszczone przez prawdziwy
    kod czujnika (obroty.c + podglad.c). Do sprawdzenia okna bez czujnika i do prob algorytmu."""

    def __init__(self, lib=None, obwod=2.105, r_m=0.025, ziarno=1, wstrzasy=0.01, szum=1.0):
        self.lib = lib or biblioteka()
        self.o = ctypes.create_string_buffer(self.lib.sym_rozm_obr())
        self.p = ctypes.create_string_buffer(self.lib.sym_rozm_pod())
        self.lib.obroty_init(self.o)
        self.lib.podglad_init(self.p)
        self.b = ctypes.create_string_buffer(20)
        self.obwod, self.r_m = obwod, r_m
        self.rnd = random.Random(ziarno)
        self.t = 0
        self.nast = 0           # tykniecie (256 Hz) nastepnej probki - wylicza je obroty_odstep jak w czujniku
        self.fi = 0.0
        self.obr_prawdziwe = 0.0
        self.wstrzas = 0
        self.p_wstrzasu, self.k_szumu = wstrzasy, szum

    def polecenie(self, s):
        a = s.strip().lower().split()
        if len(a) >= 2 and a[0] == "pod" and a[1] in "0123":
            prog = int(a[2]) if len(a) > 2 and a[2].isdigit() else 0
            self.lib.podglad_tryb(self.p, int(a[1]), prog)
            return f"OK pod {a[1]} prog={prog or 2000}\r\n"
        if a and a[0] == "info":
            return "SPD70W DEMO vdd=3000mV\r\n"
        return "BLAD nieznane (demo zna: pod N, info)\r\n"

    def predkosc(self, s):
        """km/h w chwili s (sekundy): postoj, rozpedzanie, jazda z wahaniem, hamowanie, petla co 60 s"""
        c = s % 60
        if c < 3:
            return 0.0
        if c < 10:
            return 30.0 * (c - 3) / 7
        if c < 50:
            return 30.0 + 8 * math.sin((c - 10) / 6)
        if c < 55:
            return 30.0 * (55 - c) / 5
        return 0.0

    def krok(self):
        """jedno tykniecie (1/256 s) -> lista ramek (bytes) do wyslania. Probka tylko w chwili wyliczonej przez
        obroty_odstep (jak w czujniku), fizyka kola co tykniecie."""
        s = self.t / TYKN
        v = self.predkosc(s) / 3.6
        w = 2 * math.pi * v / self.obwod
        self.fi += w / TYKN
        self.obr_prawdziwe += v / self.obwod / TYKN
        if self.t < self.nast:
            return self._ramki()
        c = w * w * self.r_m / 9.81 * 1000
        sz = (40 + 6 * v) * self.k_szumu
        x = 1000 * math.cos(self.fi) + c + self.rnd.gauss(0, sz)
        z = 1000 * math.sin(self.fi) + self.rnd.gauss(0, sz)
        y = self.rnd.gauss(0, sz / 2)
        if v > 1 and self.wstrzas == 0 and self.rnd.random() < self.p_wstrzasu:
            self.wstrzas = self.rnd.randint(1, 3)          # dziura: 1-3 probki po kilka g
        if self.wstrzas:
            self.wstrzas -= 1
            x += self.rnd.uniform(-6000, 6000)
            z += self.rnd.uniform(-6000, 6000)
            y += self.rnd.uniform(-3000, 3000)
        xyz = [max(-16376, min(16376, int(a))) // 8 * 8 for a in (x, y, z)]
        zm = self.lib.obroty_probka(self.o, xyz[0], xyz[2], self.t)
        self.lib.podglad_probka(self.p, xyz[0], xyz[1], xyz[2], self.t, zm)
        self.nast = self.t + max(1, self.lib.sym_odstep(self.o, self.t))
        return self._ramki()

    def _ramki(self):
        ramki = []
        for _ in range(4):
            n = self.lib.podglad_ramka(self.p, self.o, self.t, self.b)
            if not n:
                break
            ramki.append(bytes(self.b.raw[:n]))
            self.lib.podglad_wyslana(self.p)
        self.t += 1
        return ramki


def kmh(okres_1024, obwod_mm):
    return 0.0 if not okres_1024 else obwod_mm / 1000 / (okres_1024 / 1024) * 3.6
