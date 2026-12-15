#!/usr/bin/env python3
# Konsola czujnika SPD70W przez Bluetooth (usluga NUS).
# Uzycie: konsola.py [-t SEKUNDY] polecenie [polecenie ...]   np. konsola.py info   konsola.py -t 30 i2c
import asyncio, sys
from bleak import BleakScanner, BleakClient
RX = "6e400002-b5a3-f393-e0a9-e50e24dcca9e"   # zapis do czujnika
TX = "6e400003-b5a3-f393-e0a9-e50e24dcca9e"   # powiadomienia z czujnika
NAZWA = "SPD70W"

async def main(polecenia, czekaj):
    dev = await BleakScanner.find_device_by_name(NAZWA, timeout=15)
    if not dev:
        sys.exit("Nie widze SPD70W (czujnik spi? potrzasnij / sprawdz zasilanie)")
    # BlueZ czasem nie zdazy z polaczeniem przy reklamie co 1 s - kilka prob
    c = BleakClient(dev, timeout=20)
    for proba in range(3):
        try:
            await c.connect(); break
        except Exception as e:
            print(f"(proba {proba+1}: {type(e).__name__})", file=sys.stderr)
            await asyncio.sleep(1)
    else:
        sys.exit("Nie udalo sie polaczyc z SPD70W")
    try:
        await c.start_notify(TX, lambda h, d: print(d.decode("utf-8", "replace"), end="", flush=True))
        for p in polecenia:
            await c.write_gatt_char(RX, p.encode(), response=True)
            await asyncio.sleep(czekaj)
    finally:
        await c.disconnect()
a = sys.argv[1:]
t = 2.0
if len(a) >= 2 and a[0] == "-t":
    t = float(a[1]); a = a[2:]
asyncio.run(main(a or ["info"], t))
