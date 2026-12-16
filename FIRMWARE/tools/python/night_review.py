"""ローカルレビュー指摘の再現試験 (#2 空行での改行誤学習 / #3 LSCR,0成立時FAIL / #6 初回BRCVのCR/LF分割)."""
import os
import sys
import time

import serial

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev, PORT  # noqa: E402

results = []


def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "  :: " + str(detail)[:300]), flush=True)


def bsnd(d, a, n):
    return d.bin_cmd(f"BSND,{a:X},{n:X}", n)[1]


def S(ops):
    return b"".join(bytes([op, a >> 8, a & 0xff, v]) for op, a, v in ops)


# #2 LF-only host が空行を送った後の BRCV (本体先頭 0x0D)
for eol, first in [(b"\n", b"\r"), (b"\r", b"\n")]:
    d = Dev()
    d.write(b"HVER" + eol + eol)                     # 空行 (同じ改行文字の連続)
    d.read_status()
    d.drain(0.2)
    body = first + bytes(range(1, 16))
    d.write(b"BRCV,0,10" + eol + body)
    st, _ = d.read_status(timeout=3)
    back = bsnd(d, 0, 0x10)
    check(f"#2 blank line then BRCV eol={eol!r} first={first!r}", st == "OK" and back == body, (st, back.hex()))
    d.close()
    time.sleep(0.3)

# #6 接続直後の初回コマンドが BRCV で CR と LF が別パケット
for trial in range(3):
    s = serial.Serial(PORT, 115200, timeout=0.1)
    s.dtr = True
    time.sleep(0.3)
    s.reset_input_buffer()
    s.write(b"BRCV,0,10\r")
    s.flush()
    time.sleep(0.05)                                 # 別USBパケットにする
    body = bytes(range(0x30, 0x40))
    s.write(b"\n" + body)
    time.sleep(0.3)
    r1 = s.read(100)
    s.write(b"BSND,0,10\r\n")
    time.sleep(0.3)
    r2 = s.read(200)
    s.close()
    check(f"#6 first BRCV with split CR/LF (trial {trial})", r1.startswith(b"OK") and body in r2, (r1, r2[:40]))
    time.sleep(0.3)

# #6 補足: 改行未学習でCRのみのホスト(次がLFでない本体) は先頭バイトを失わない
s = serial.Serial(PORT, 115200, timeout=0.1)
s.dtr = True
time.sleep(0.3)
s.reset_input_buffer()
s.write(b"BRCV,0,10\r")
s.flush()
time.sleep(0.05)
body = b"A" + bytes(range(1, 16))
s.write(body)
time.sleep(0.3)
r1 = s.read(100)
s.write(b"BSND,0,10\r")
time.sleep(0.3)
r2 = s.read(200)
s.close()
check("#6 first BRCV CR-only, body not LF", r1.startswith(b"OK") and body in r2, (r1, r2[:40]))
time.sleep(0.3)

# #3 LSCR,0 で条件成立は OK、不成立は FAIL
d = Dev()
d.cmd("SPON", timeout=3)
d.cmd("SMWR,7000,0,1")
_, ln = d.cmd("SMRD,8000")
v = int(ln[-1].split(":")[1], 16)
d.cmd("LSCR,0")
for name, ops, exp in [
    ("compare match", [(1, 0x8000, 0), (6, 0, v), (0xFE, 0, 0), (0xFF, 0, 0)], "OK"),
    ("compare mismatch loop", [(1, 0x8000, 0), (6, 0, v ^ 0xff), (0x0A, 0, 0xFE), (0xFF, 0, 0)], "FAIL"),
    ("AND zero", [(1, 0x8000, 0), (7, 0, (~v) & 0xff), (0xFE, 0, 0), (0xFF, 0, 0)], "OK"),
    ("XOR equal", [(1, 0x8000, 0), (9, 0, v), (0xFE, 0, 0), (0xFF, 0, 0)], "OK"),
]:
    d.write(f"BRCV,E000,{len(ops) * 4:X}\r\n".encode() + S(ops))
    d.read_status()
    st, _ = d.cmd("BSCR,E000", timeout=5)
    check(f"#3 LSCR,0 {name} -> {exp}", st == exp, st)
d.cmd("LSCR")
d.cmd("SPOFF", timeout=3)
d.close()
print(f"SUMMARY {sum(r[1] for r in results)}/{len(results)} passed")
