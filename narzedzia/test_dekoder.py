#!/usr/bin/env python3
# Testy dekodera podgladu: ramki z kodu C czujnika (test_podglad zrzut) i zgodnosc
# symulacji na PC z czujnikiem w demo. Uruchamia testy.sh.
import os, subprocess, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import podglad_dekoder as d

bledy = 0
def blad(s):
    global bledy
    bledy += 1
    print("BLAD:", s)

# 1. ramki z C: stan, potem 5 probek o znanych wartosciach (testy/test_podglad.c, punkt 2)
linie = subprocess.run([sys.argv[1], "zrzut"], capture_output=True, text=True, check=True).stdout.split()
dk = d.Dekoder()
zd = []
for l in linie[:3]:
    zd += dk.ramka(bytes.fromhex(l))
st = zd[0]
if st["typ"] != "stan" or st["kat"] != -12345 or st["obroty"] != 777 or st["cx"] != -1500 or st["cz"] != 2000 or not st["z_obrot"]:
    blad(f"stan {st}")
pr = [p for z in zd if z["typ"] == "probki" for p in z["p"]]
wz = [(8, -8, 16376), (-16384, 0, 1000), (2000, -2000, 8), (0, 0, 0), (-8, 8, -16384)]
if len(pr) != 5:
    blad(f"probek {len(pr)}")
for i, (p, w) in enumerate(zip(pr, wz)):
    if tuple(p[1:4]) != w or p[0] != 250 + i or bool(p[4] & 2) != (i == 2):
        blad(f"probka {i}: {p} zamiast {w}")

# 2. czas probek z mlodszego bajtu: przez granice 256 i probki starsze od stanu
dk = d.Dekoder()
dk.baza = 1000; dk.mn = 1
if dk._pelny(1000 & 0xFF) != 1000 or dk._pelny((1000 - 150) & 0xFF) != 850 or dk._pelny((1000 + 20) & 0xFF) != 1020:
    blad("czas probek")
# probka starsza od stanu o kilka sekund dzieki bitom 8-12 tykniecia w ramce
for t in (3000, 100, 1000 - 900, 1000 + 40, 1000 - 3500):
    if dk._pelny(t & 0xFF, (t >> 8) & 0x1F) != t:
        blad(f"czas probki z bitami 8-12: {t} -> {dk._pelny(t & 0xFF, (t >> 8) & 0x1F)}")
# stary czujnik (32 Hz): czas x8
dk = d.Dekoder(); st = bytearray(20); st[0] = d.STAN; st[2:6] = (500).to_bytes(4, "little")
dk.ramka(bytes(st))
if dk.baza != 4000 or dk.mn != 8:
    blad(f"stary zegar: baza {dk.baza} mn {dk.mn}")

# 3. demo przez kod czujnika: symulacja na PC liczy tyle samo co czujnik (tryb ciagly od poczatku)
lib = d.biblioteka()
dm = d.Demo(lib)
dm.polecenie("pod 3")
dk, sym = d.Dekoder(), d.Symulacja(lib)
ost = s = None
for _ in range(d.TYKN * 40):
    for r in dm.krok():
        for z in dk.ramka(r):
            if z["typ"] == "stan":
                ost = z
            elif z["typ"] == "probki":
                for t, x, y, zz, f in z["p"]:
                    s = sym.probka(t, x, zz) or s
if not ost or not s or ost["obroty"] < 50 or abs(ost["obroty"] - s["obroty"]) > 1 or dk.n_luk:
    blad(f"demo: czujnik {ost and ost['obroty']}, PC {s and s['obroty']}, luk {dk.n_luk}")
print(f"TESTY DEKODERA: {bledy} bledow" if bledy else "TESTY DEKODERA OK")
sys.exit(1 if bledy else 0)
