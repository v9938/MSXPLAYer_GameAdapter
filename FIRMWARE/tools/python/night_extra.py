"""追加試験: SMTW/IOTW大容量(slot2/FFFF)、MDMP/SMMR一致、DTR無しホスト、大量テキスト出力."""
import os
import sys
import time

import serial

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev, PORT, djb2x  # noqa: E402

results = []


def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "  :: " + str(detail)[:300]), flush=True)


d = Dev()
d.cmd("SPON", timeout=3)
d.cmd("SMWR,7000,0,1")

# 大容量 SMTW (slot2) / IOTW (FFFF)
t = time.time()
st, _ = d.cmd("SMTW,0,10000,0,2", timeout=10)
check("SMTW 64KB slot2", st == "OK", (st, time.time() - t))
t = time.time()
st, _ = d.cmd("IOTW,FFFF,10000,0", timeout=10)
check("IOTW 64KB to FFFF", st == "OK", (st, time.time() - t))
t = time.time()
st, _ = d.cmd("IOTR,FFFF,10000,0", timeout=10)
check("IOTR 64KB from FFFF", st == "OK", (st, time.time() - t))
st, ln = d.cmd("SMTR,0,10000,0", timeout=10)
check("SMTR 64KB default slot", st == "OK", st)
st, ln = d.cmd("SMTH,0,10000,0", timeout=10)
check("SMTH 64KB (len clipped to FFFF?)", st == "OK" and ln, ln)
print("   SMTH 64KB ->", ln[-1] if ln else ln)

# MDMP/SMMR vs SDMP/SMRD 一致 (KOEI ROM域)
ok = True
for a in [0x4000, 0x4100, 0x8000, 0x9FF0]:
    _, l1 = d.cmd(f"SDMP,{a:X},10")
    _, l2 = d.cmd(f"MDMP,{a:X},10")
    ok &= l1 == l2
    _, s1 = d.cmd(f"SMRD,{a:X}")
    _, s2 = d.cmd(f"SMMR,{a:X}")
    ok &= s1 == s2
check("MDMP==SDMP, SMMR==SMRD", ok)

# 大量テキスト出力: SDMP 64KB (4096行 + ASCII)
t = time.time()
d.write(b"SDMP,0,10000\r\n")
buf = b""
t_end = time.time() + 30
while time.time() < t_end:
    buf += d.s.read(1 << 16)
    if buf.endswith(b"OK\n"):
        break
lines = [x for x in buf.split(b"\n") if x[:4].isalnum() and b"  " in x]
check("SDMP 64KB text 4096 lines", len(lines) == 4096 and buf.endswith(b"OK\n"), (len(lines), time.time() - t))
d.cmd("SPOFF", timeout=3)
d.close()

# DTR無しホスト (DTR/RTS=False のまま操作)
s = serial.Serial()
s.port = PORT
s.baudrate = 115200
s.timeout = 0.1
s.dtr = False
s.rts = False
s.open()
time.sleep(0.3)
s.reset_input_buffer()
s.write(b"HVER\r\n")
time.sleep(0.5)
r = s.read(1000)
check("DTR off: HVER", b"FIRMWARE VER" in r and r.rstrip().endswith(b"OK"), r)
s.write(b"BRCV,0,100\r\n" + bytes(range(256)) + b"BSND,0,100\r\n")
time.sleep(0.8)
r = s.read(4000)
check("DTR off: BRCV/BSND", bytes(range(256)) in r, len(r))
s.close()

print(f"SUMMARY {sum(r[1] for r in results)}/{len(results)} passed")
