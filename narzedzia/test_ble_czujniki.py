#!/usr/bin/env python3
# Testy ble_czujniki.py
import struct
import ble_czujniki as b
U = lambda k: "0000" + k + b.OGON
W = lambda w: {n: v for n, v, _ in w}
c = b.Czujnik()
assert W(c.wiadomosc(U("2a37"), bytes([0, 72]), 0)) == {"tetno": 72}
assert W(c.wiadomosc(U("2a37"), struct.pack("<BHHH", 1 | 8 | 16, 300, 5, 1024), 0)) == {"tetno": 300, "odstep RR": 1000}
# predkosc: 2 obroty w 0,5 s = 4 obr/s; przewiniecie czasu 16 bit i licznika 32 bit
csc = lambda n, t: struct.pack("<BIH", 1, n & 0xFFFFFFFF, t & 0xFFFF)
assert W(c.wiadomosc(U("2a5b"), csc(-1, -256), 0)) == {"predkosc": 0}
assert W(c.wiadomosc(U("2a5b"), csc(1, 256), 1)) == {"predkosc": 4}
assert W(c.wiadomosc(U("2a5b"), csc(1, 256), 2)) == {"predkosc": 4}, "powtorka krotko po obrocie trzyma predkosc"
assert W(c.wiadomosc(U("2a5b"), csc(1, 256), 4.5)) == {"predkosc": 0}, "cisza = stoi"
assert W(c.wiadomosc(U("2a5b"), csc(2, 1280), 5)) == {"predkosc": 1}
assert W(c.wiadomosc(U("2a5b"), csc(2, 1800), 6)) == {"predkosc": 0}, "nowy czas bez obrotu = STOP"
assert W(c.wiadomosc(U("2a5b"), csc(0, 1900), 7)) == {"predkosc": 0}, "czujnik po restarcie - bez skoku"
# korba: 1 obrot w 2/3 s = ok. 90 obr/min
c.wiadomosc(U("2a5b"), struct.pack("<BHH", 2, 65535, 0), 0)
assert abs(W(c.wiadomosc(U("2a5b"), struct.pack("<BHH", 2, 0, 683), 1))["kadencja"] - 90) < .1
# moc ujemna, udzial nogi i korba
w = struct.pack("<HhBHH", 1 | 32, -5, 101, 10, 1000); assert W(c.wiadomosc(U("2a63"), w, 0)) == {"moc": -5, "udzial nogi": 50.5, "kadencja": 0}
assert W(c.wiadomosc(U("2a63"), struct.pack("<HhBHH", 1 | 32, 250, 100, 11, 2024), 1)) == {"moc": 250, "udzial nogi": 50, "kadencja": 60}
assert W(c.wiadomosc(U("2ad2"), struct.pack("<HHHh", 4 | 64, 3050, 180, 210), 0)) == {"predkosc": 30.5, "kadencja": 90, "moc": 210}
assert W(c.wiadomosc(U("2a19"), bytes([88]), 0)) == {"bateria": 88}
assert c.wiadomosc(U("2a5b"), b"\x01\x02", 0) == [] and c.wiadomosc(U("2a37"), b"", 0) == []
assert c.wiadomosc("6e400003-b5a3-f393-e0a9-e50e24dcca9e", b"x", 0) is None
assert b.rodzaj([U("180d"), U("180f")]) == "tetno" and b.rodzaj([], "SPD70W") == "czujnik SPD70W" and b.rodzaj([b.NUS]) == ""
print("TESTY CZUJNIKOW BLE OK")
