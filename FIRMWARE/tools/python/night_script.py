"""BSCR/LSCR詳細試験: JMP前後、AND/OR/XOR分岐、LSCR境界(0,1,FFFF,10000以上)、PUSH先境界、ループ長時間."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev  # noqa: E402

results = []


def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "  :: " + str(detail)[:300]), flush=True)


def S(ops):
    return b"".join(bytes([op, a >> 8, a & 0xff, v]) for op, a, v in ops)


d = Dev()
d.cmd("SPON", timeout=3)
d.cmd("SMWR,7000,0,1")
st, ln = d.cmd("SMRD,8000")
v = int(ln[-1].split(":")[1], 16)


def run(ops, addr=0xE000, slot="", timeout=5):
    d.write(f"BRCV,{addr:X},{len(ops) * 4:X}\r\n".encode() + S(ops))
    d.read_status()
    return d.cmd(f"BSCR,{addr:X}{slot}", timeout=timeout)[0]


def peek(addr, n=1):
    st, data = d.bin_cmd(f"BSND,{addr:X},{n:X}", n)
    return data


# AND/OR/XOR 分岐
check("AND zero skips", run([(1, 0x8000, 0), (7, 0, (~v) & 0xff), (0xFE, 0, 0), (0xFF, 0, 0)]) == "OK")
check("AND nonzero not skip", run([(1, 0x8000, 0), (7, 0, v | 1 if v else 1), (0xFE, 0, 0), (0xFF, 0, 0)]) == ("FAIL" if v & (v | 1 if v else 1) else "OK"))
check("XOR equal skips", run([(1, 0x8000, 0), (9, 0, v), (0xFE, 0, 0), (0xFF, 0, 0)]) == "OK")
check("OR zero only when both 0", run([(1, 0x8000, 0), (8, 0, 0), (0xFE, 0, 0), (0xFF, 0, 0)]) == ("OK" if v == 0 else "FAIL"))

# JMP 前方/後方/範囲外
check("JMP forward over abort", run([(0x0A, 0, 2), (0xFE, 0, 0), (0xFF, 0, 0)]) == "OK")
check("JMP backward out of bounds", run([(0x0A, 0, 0xF0)], addr=0) == "FAIL")
check("JMP forward beyond buffer end", run([(0x0A, 0, 0x7F)], addr=0xFFF0) == "OK")

# PUSH 先 FFFF
d.cmd("BCLR,FFFF,1,0")
run([(1, 0x8000, 0), (0x0B, 0xFFFF, 0), (0xFF, 0, 0)])
check("PUSH to FFFF", peek(0xFFFF) == bytes([v]))

# LSCR 境界
for n, exp_fail in [(1, True), (0x10, True)]:
    d.cmd(f"LSCR,{n:X}")
    st = run([(1, 0x8000, 0), (6, 0, v ^ 0xff), (0x0A, 0, 0xFE), (0xFF, 0, 0)])
    check(f"LSCR {n:X} loop-out", st == "FAIL", st)
d.cmd("LSCR,FFFF")
t = time.time()
st = run([(1, 0x8000, 0), (6, 0, v ^ 0xff), (0x0A, 0, 0xFE), (0xFF, 0, 0)], timeout=20)
check("LSCR FFFF loop-out (65535 reads)", st == "FAIL", (st, time.time() - t))
st, ln = d.cmd("HINF")
check("HINF SCRLOOP FFFF", "SCRLOOP,65535" in ln, ln)
d.cmd("LSCR,20000")
st, ln = d.cmd("HINF")
check("LSCR 20000 kept (Issue #9)", "SCRLOOP,131072" in ln, ln)
t = time.time()
st = run([(1, 0x8000, 0), (6, 0, v ^ 0xff), (0x0A, 0, 0xFE), (0xFF, 0, 0)], timeout=30)
dt = time.time() - t
check("LSCR 20000 loop-out", st == "FAIL", (st, dt))
st, ln = d.cmd("HVER")
check("alive after long script", st == "OK")
d.cmd("LSCR,0")
st = run([(1, 0x8000, 0), (6, 0, v ^ 0xff), (0x0A, 0, 0xFE), (0xFF, 0, 0)], timeout=5)
check("LSCR 0 behaviour (FAIL or bounded)", st in ("OK", "FAIL"), st)
d.cmd("LSCR")

# 長いWait(FFFF us)を並べてもUSBが生きている(Core0独立)
d.write(b"BRCV,E000,40\r\n" + S([(5, 0xFFFF, 0)] * 15 + [(0xFF, 0, 0)]))
d.read_status()
d.write(b"BSCR,E000\r\n")
time.sleep(0.1)
t = time.time()
d.write(b"BRCV,100,10\r\n" + bytes(range(16)))     # BRCVはBSCR完了待ちで保留される(順序保証)
st1, _ = d.read_status(timeout=3)
st2, _ = d.read_status(timeout=3)
check("long BSCR then BRCV ordered", (st1, st2) == ("OK", "OK"), (st1, st2, time.time() - t))
check("BRCV data after long BSCR", peek(0x100, 16) == bytes(range(16)))

d.cmd("SPOFF", timeout=3)
d.close()
print(f"SUMMARY {sum(r[1] for r in results)}/{len(results)} passed")
