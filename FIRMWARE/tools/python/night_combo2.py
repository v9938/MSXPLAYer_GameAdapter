"""追加組合せ試験: ERROFFバッチ、長Wait BSCR中のBRCV/RMRD、HSET変更後の読出し一致、SSEL切替、LED連打."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev, djb2x  # noqa: E402

results = []


def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "  :: " + str(detail)[:300]), flush=True)


def script(ops):
    return b"".join(bytes([op, a >> 8, a & 0xff, v]) for op, a, v in ops)


d = Dev()
d.cmd("SPON", timeout=3)
d.cmd("RMSET,7000,8000,2000")
st, rom = d.bin_cmd("RMRD,0,4", 0x8000)
check("ref RMRD", st == "OK" and len(rom) == 0x8000)
d.cmd("SMWR,7000,0,1")

# 1) 長WaitのBSCR(200ms)直後にBRCV(別領域)とRMRD -> 順序と内容
d.write(b"BRCV,F000,8\r\n" + script([(5, 0xFFFF, 0), (0xFF, 0, 0)]))
d.read_status()
body = bytes((i * 13) & 0xff for i in range(0x1000))
t = time.time()
d.write(b"BSCR,F000\r\nBSCR,F000\r\nBRCV,1000,1000\r\n" + body + b"RMRD,1,2\r\nBSND,1000,1000\r\n")
sts = [d.read_status(timeout=3)[0] for _ in range(3)]
st, data = d.bin_cmd("", 0) if False else ("", b"")
buf = d._leftover
t_end = time.time() + 5
while len(buf) < 0x4000 and time.time() < t_end:
    buf += d.s.read(0x4000 - len(buf))
d._leftover = buf[0x4000:]
st4, _ = d.read_status(timeout=3)
buf2 = d._leftover
t_end = time.time() + 5
while len(buf2) < 0x1000 and time.time() < t_end:
    buf2 += d.s.read(0x1000 - len(buf2))
d._leftover = buf2[0x1000:]
st5, _ = d.read_status(timeout=3)
check("BSCR wait x2 + BRCV + RMRD + BSND pipeline", sts == ["OK"] * 3 and buf[:0x4000] == rom[0x2000:0x6000]
      and st4 == "OK" and buf2[:0x1000] == body and st5 == "OK", (sts, st4, st5, time.time() - t))
d.cmd("SMWR,7000,0,1")

# 2) ERROFFで大量実行 -> ERRONで集計
d.cmd("ERROFF")
n_ok, n_ng = 500, 7
d.write(b"SMRD,8000\r\n" * 0 + b"SSEL,1\r\n" * n_ok + b"SSEL,5\r\n" * n_ng)
time.sleep(1.0)
st, ln = d.cmd("ERRON")
check("ERROFF batch counts (ERROFF itself counts as 1 PASS)", f"PASS : {n_ok + 1}" in ln and f"FAIL : {n_ng}" in ln and st == "FAIL", ln)
st, _ = d.cmd("ERRON")
check("ERRON second time resets", st == "OK")

# 3) ERROFF中のBSCR結果(passCount/errCount)
d.cmd("ERROFF")
d.write(b"BRCV,F000,8\r\n" + script([(0, 0, 0), (0xFF, 0, 0)]))
time.sleep(0.2)
d.write(b"BSCR,F000\r\n")
time.sleep(0.2)
st, ln = d.cmd("ERRON")
check("ERROFF BRCV+BSCR silent then ERRON", st == "OK", (st, ln))

# 4) HSET RDWAIT 変更での読出し一致 (最小/大)
for rw in [0x20, 0x100, 0x64]:
    d.cmd(f"HSET,1,{rw:X}")
    st, ln = d.cmd("SMTH,8000,2000,0")
    exp = f"2000 : {djb2x(rom[:0x2000]):08x}"
    check(f"RDWAIT={rw:X} SMTH match", st == "OK" and ln and ln[-1].strip() == exp, (ln, exp))
d.cmd("HSET,1")
d.cmd("HSET,0,10")
st, ln = d.cmd("SMTH,8000,2000,0")
check("MEMWAIT=10 SMTH match", ln and ln[-1].strip() == f"2000 : {djb2x(rom[:0x2000]):08x}", ln)
d.cmd("HSET,0")

# 5) SSEL切替とslot省略
d.cmd("SSEL,2")
st, ln = d.cmd("SMTH,8000,100,0")
check("SSEL2 default -> FF hash", ln and ln[-1].strip() == f"0100 : {djb2x(b'\xff' * 0x100):08x}", ln)
st, ln = d.cmd("SMTH,8000,100,0,1")
check("SSEL2 + explicit slot1", ln and ln[-1].strip() == f"0100 : {djb2x(rom[:0x100]):08x}", ln)
d.cmd("SSEL,1")

# 6) LED連打 + 読出し混在
d.write(b"".join(f"LEDACC,{i & 0x7f:X},7,7\r\nSMRD,8000\r\n".encode() for i in range(200)))
cnt = 0
t_end = time.time() + 10
buf = d._leftover
d._leftover = b""
while time.time() < t_end and buf.count(b"OK\n") < 400:
    buf += d.s.read(65536)
check("LED x200 interleaved", buf.count(b"OK\n") == 400 and buf.count(f"8000 : {rom[0]:02x}".encode()) == 200,
      buf.count(b"OK\n"))
d.cmd("LEDACC")

# 7) P6MODE切替後の読出し(PC6001 16Kモード) -> 元に戻して一致
d.cmd("HSET,3,1")
st, _ = d.cmd("SMRD,6000")
check("P6MODE read OK", st == "OK", st)
d.cmd("HSET,3,0")
st, ln = d.cmd("SMTH,8000,100,0")
check("after P6MODE off match", ln and ln[-1].strip() == f"0100 : {djb2x(rom[:0x100]):08x}", ln)

# 8) SRST挟み
st, _ = d.cmd("SRST")
check("SRST", st == "OK")
d.cmd("SMWR,7000,0,1")
st, ln = d.cmd("SMTH,8000,100,0")
check("after SRST match", ln and ln[-1].strip() == f"0100 : {djb2x(rom[:0x100]):08x}", ln)

d.cmd("SPOFF", timeout=3)
d.close()
print(f"SUMMARY {sum(r[1] for r in results)}/{len(results)} passed")
