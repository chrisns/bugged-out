#!/usr/bin/env python3
"""Hands-free reflash: 1200bps-touch a running touch-enabled board into its UF2
bootloader, then copy the UF2. Usage: touchflash.py <console_port> [uf2]"""
import serial, time, os, sys, subprocess, glob
port = sys.argv[1]
uf2  = sys.argv[2] if len(sys.argv) > 2 else \
    "/Users/cns/httpdocs/bugged-out/takeover-poc/bugged-out-takeover/build/zephyr/zephyr.uf2"
DRIVE="/Volumes/XIAO-SENSE"
print(f"[touchflash] 1200bps touch on {port}")
try:
    s=serial.Serial(port,1200,timeout=1); time.sleep(0.5); s.close()
except Exception as e:
    print("touch open note:",e)
# wait for the bootloader drive
for _ in range(20):
    if os.path.isdir(DRIVE): break
    time.sleep(0.5)
else:
    print("[touchflash] FAIL: no bootloader drive after touch"); sys.exit(1)
import time as _t
for _i in range(6):
    _t.sleep(1)
    r=subprocess.run(["cp","-X",uf2,DRIVE+"/"])
    if r.returncode==0: subprocess.run(["sync"]); break
else:
    print("[touchflash] FAIL: cp kept erroring"); sys.exit(1)
print("[touchflash] flashed; waiting for reboot")
time.sleep(7)
print("[touchflash] ports:", sorted(glob.glob("/dev/cu.usbmodem*")))
