#!/usr/bin/env python3
# Podglad predkosci z czujnika SPD70W przez BLE CSC (0x2A5B) - jak widzi go telefon/licznik BLE.
# Uzycie: csc.py [SEKUNDY] [OBWOD_MM]   np. csc.py 60 2105
import asyncio, sys, time
from bleak import BleakScanner, BleakClient
POMIAR = "00002a5b-0000-1000-8000-00805f9b34fb"
NAZWA = "SPD70W"

async def main(sek, obwod):
    dev = await BleakScanner.find_device_by_name(NAZWA, timeout=15)
    if not dev:
        sys.exit("Nie widze SPD70W (czujnik spi? zakrec kolem)")
    t0 = time.time()
    pop = [None]
    def odbior(h, d):
        obr = int.from_bytes(d[1:5], "little"); t = int.from_bytes(d[5:7], "little")
        kmh = ""
        if pop[0]:
            dn, dt = obr - pop[0][0], (t - pop[0][1]) & 0xFFFF
            if dt: kmh = f"{dn * obwod / 1000 / (dt / 1024) * 3.6:6.1f} km/h"
        print(f"{time.time() - t0:6.2f} s  obroty={obr} czas={t / 1024:7.3f} {kmh}", flush=True)
        pop[0] = (obr, t)
    async with BleakClient(dev, timeout=20) as c:
        await c.start_notify(POMIAR, odbior)
        print(f"polaczono, slucham {sek} s", flush=True)
        await asyncio.sleep(sek)

asyncio.run(main(float(sys.argv[1]) if len(sys.argv) > 1 else 60, float(sys.argv[2]) if len(sys.argv) > 2 else 2105))
