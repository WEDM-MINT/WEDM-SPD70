#!/usr/bin/env python3
# Aktualizacja SPD70W przez Bluetooth (Nordic Secure DFU, SDK 15.3) z komputera, bez kabla.
# Uzycie: dfu.py paczka.zip
#  1. jesli czujnik dziala jako SPD70W - wysyla mu "dfu" (przelacza sie w bootloader SPD70_DFU),
#  2. laczy sie z SPD70_DFU i wysyla paczke (init packet + program), sprawdzajac CRC kazdego kawalka.
# Paczke robi zrob_paczke.sh (podpis kluczem firmware/klucze/prywatny.pem - bootloader innej nie przyjmie).
import asyncio, json, struct, sys, zipfile, zlib
from bleak import BleakScanner, BleakClient

CP  = "8ec90001-f315-4f60-9fb8-838830daea50"   # punkt sterowania
PKT = "8ec90002-f315-4f60-9fb8-838830daea50"   # dane
NUS_RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"
KAWALEK = 20                                    # MTU 23 -> 20 bajtow na pakiet
PRN = 4
PRZERWA = 0.01   # s miedzy pakietami
# bez potwierdzen co N pakietow BlueZ zalewal czujnik i gubil dane (ATT 0x0E)

class Dfu:
    def __init__(self, c, wypisz=print):
        self.c = c
        self.odp = asyncio.Queue()
        self.wypisz = wypisz

    def _powiadomienie(self, h, d):
        self.odp.put_nowait(bytes(d))

    async def polecenie(self, dane):
        await self.c.write_gatt_char(CP, bytes(dane), response=True)
        r = await asyncio.wait_for(self.odp.get(), 10)
        if r[0] != 0x60 or r[1] != dane[0] or r[2] != 0x01:
            raise RuntimeError(f"DFU blad: polecenie {dane[0]:02X} odpowiedz {r.hex()}")
        return r[3:]

    async def wyslij_kawal(self, typ, kawal):
        await self.polecenie([0x01, typ] + list(struct.pack("<I", len(kawal))))   # CREATE
        licz = 0
        for i in range(0, len(kawal), KAWALEK):
            await self.c.write_gatt_char(PKT, kawal[i:i + KAWALEK], response=False)
            await asyncio.sleep(PRZERWA)
            licz += 1
            if licz % PRN == 0:
                r = await asyncio.wait_for(self.odp.get(), 10)   # 60 03 01 offset crc
                if r[:3] != bytes([0x60, 0x03, 0x01]):
                    raise RuntimeError(f"DFU: zle potwierdzenie {r.hex()}")
        r = await self.polecenie([0x03])                       # CALC CHECKSUM
        while not self.odp.empty():
            self.odp.get_nowait()
        return struct.unpack("<II", r[0:8])

    async def wyslij_obiekt(self, typ, dane):
        r = await self.polecenie([0x06, typ])                       # SELECT
        max_rozm, = struct.unpack("<I", r[0:4])
        crc = 0
        for start in range(0, len(dane), max_rozm):
            kawal = dane[start:start + max_rozm]
            crc_ok = zlib.crc32(kawal, crc)
            # BlueZ gubi czasem pakiety "bez odpowiedzi" - kawalek z zlym CRC wysylamy jeszcze raz
            # (ponowne CREATE kasuje niedokonczony obiekt w czujniku).
            for proba in range(4):
                off, crc_dev = await self.wyslij_kawal(typ, kawal)
                if off == start + len(kawal) and crc_dev == crc_ok:
                    break
                self.wypisz(f"  kawalek {start}: zgubione dane ({off}/{start+len(kawal)}), ponawiam")
            else:
                raise RuntimeError("DFU: kawalek nie przeszedl 4 razy")
            crc = crc_ok
            await self.polecenie([0x04])                           # EXECUTE
            self.wypisz(f"  {start + len(kawal)}/{len(dane)} B")

async def znajdz(nazwa, czas):
    return await BleakScanner.find_device_by_name(nazwa, timeout=czas)

async def znajdz_ktorys(nazwy, czas):
    # jedno skanowanie na oba tryby - dwa osobne (4 s + 15 s) w zamknietej obudowie czasem nie trafialy
    znal = asyncio.get_running_loop().create_future()
    def cb(d, adv):
        n = adv.local_name or d.name
        if n in nazwy and not znal.done(): znal.set_result(d)
    async with BleakScanner(cb):
        try: return await asyncio.wait_for(znal, czas)
        except asyncio.TimeoutError: return None

async def polacz(dev):
    c = BleakClient(dev, timeout=20)
    for proba in range(3):
        try:
            await c.connect(); return c
        except Exception as e:
            print(f"(proba {proba+1}: {type(e).__name__})", flush=True)
            await asyncio.sleep(1)
    raise RuntimeError(f"Nie udalo sie polaczyc z {dev.name}")   # nie sys.exit - okno podgladu by sie zamknelo

def czytaj_paczke(paczka):
    z = zipfile.ZipFile(paczka)
    m = json.loads(z.read("manifest.json"))["manifest"]
    czesc = m.get("application") or m.get("bootloader") or m.get("softdevice_bootloader") or m.get("softdevice")
    return z.read(czesc["dat_file"]), z.read(czesc["bin_file"]), czesc["bin_file"]

async def wyslij_do_bootloadera(paczka, wypisz=print, czas=60):
    """Czeka na czujnik w trybie SPD70_DFU (po poleceniu "dfu") i wysyla paczke. Osobno, zeby okno
    podgladu moglo aktualizowac czujnik przez wlasne polaczenie (dfu.py i podglad
    walczyly o jedyne polaczenie BLE czujnika)."""
    init, obraz, nazwa = czytaj_paczke(paczka)
    wypisz(f"Paczka: {nazwa} {len(obraz)} B - czekam na SPD70_DFU (do {czas} s)")
    dev = await znajdz_ktorys(("SPD70_DFU",), czas)
    if not dev:
        raise RuntimeError("czujnik nie przeszedl w tryb SPD70_DFU")
    wypisz(f"Lacze z SPD70_DFU {dev.address}")
    c = await polacz(dev)
    try:
        d = Dfu(c, wypisz)
        await c.start_notify(CP, d._powiadomienie)
        await d.polecenie([0x02] + list(struct.pack('<H', PRN)))   # potwierdzenie co PRN pakietow
        wypisz("Init packet:")
        await d.wyslij_obiekt(0x01, init)
        wypisz("Program:")
        await d.wyslij_obiekt(0x02, obraz)
        wypisz("OK - czujnik uruchamia nowy program")
    finally:
        try:
            await c.disconnect()
        except Exception:
            pass

async def main(paczka):
    dev = await znajdz_ktorys(("SPD70_DFU", "SPD70W"), 30)
    if not dev:
        sys.exit("Nie widze ani SPD70W, ani SPD70_DFU (gdy dziala okno podgladu: w nim polecenie @wgraj)")
    if (dev.name or "") != "SPD70_DFU":
        print("SPD70W -> polecenie dfu")
        c = await polacz(dev)
        try:
            await c.write_gatt_char(NUS_RX, b"dfu", response=True)
        except Exception:
            pass
        await asyncio.sleep(2)
        try:
            await c.disconnect()
        except Exception:
            pass
    await wyslij_do_bootloadera(paczka, lambda s: print(s, flush=True), 20)

if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("Uzycie: dfu.py paczka.zip")
    asyncio.run(main(sys.argv[1]))
