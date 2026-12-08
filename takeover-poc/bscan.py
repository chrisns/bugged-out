import asyncio
from bleak import BleakScanner
async def main():
    print("scanning 8s (all named devices)...", flush=True)
    devs = await BleakScanner.discover(timeout=8.0, return_adv=True)
    for d, adv in devs.values():
        nm = adv.local_name or d.name
        if nm: print(f"  {d.address}  {nm!r}  rssi={adv.rssi}", flush=True)
    hits=[(d.address, adv.local_name) for d,adv in devs.values() if (adv.local_name or '').lower().startswith('omi') or 'poc' in (adv.local_name or '').lower()]
    print("omi/poc-ish:", hits, flush=True)
asyncio.run(main())
