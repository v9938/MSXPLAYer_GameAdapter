"""異常系シーケンス試験: 電源ON/OFF連続、途中切断、BRCV途中でのclose/reopen、読まずにclose."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev  # noqa: E402

results = []


def check(name, cond, detail=""):
    results.append((name, bool(cond)))
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "  :: " + str(detail)[:300]), flush=True)


def alive(tag):
    d = Dev()
    t_end = time.time() + 15          # 送信途中の残りデータを静かになるまで捨てる
    while time.time() < t_end and d.drain(0.5):
        pass
    st, ln = d.cmd("HVER")
    check(f"{tag}: HVER alive", st == "OK", (st, ln))
    return d


# 1) SPON/SPOFF 連続 + 読出し
d = Dev()
ok = True
for i in range(30):
    a, _ = d.cmd("SPON", timeout=3)
    b, ln = d.cmd("SMRD,4000")
    c, _ = d.cmd("SPOFF", timeout=3)
    ok &= (a, b, c) == ("OK", "OK", "OK")
check("SPON/SMRD/SPOFF x30", ok)
st, _ = d.cmd("SMRD,4000")
check("SMRD after SPOFF -> FAIL", st == "FAIL", st)

# 2) パイプラインでSPOFFを挟む (後続の読出しはFAIL、次のSPONで復帰)
d.cmd("SPON", timeout=3)
d.write(b"SMTR,4000,1000,0\r\nSPOFF\r\nSMRD,4000\r\nSPON\r\nSMRD,4000\r\n")
sts = [d.read_status(timeout=4)[0] for _ in range(5)]
check("pipeline SPOFF in middle", sts == ["OK", "OK", "FAIL", "OK", "OK"], sts)

# 3) 大量出力中にclose (読まずに) -> reopen
d.cmd("RMSET,7000,8000,4000")
d.write(b"RMRD,0,80\r\n")
time.sleep(0.3)
d.close()
time.sleep(1.0)
d = alive("close during RMRD 2MiB")
d.drain(1.0)
st, data = d.bin_cmd("BSND,0,100", 0x100)
check("BSND after reopen", st == "OK" and len(data) == 0x100, (st, len(data)))

# 4) BRCV本体の途中でclose -> reopen後すぐコマンドが通る(夜間試験3-10で仕様変更)
d.write(b"BRCV,0,200\r\n" + bytes(0x80))
time.sleep(0.2)
d.close()
time.sleep(0.5)
d = Dev()
st, ln = d.cmd("HVER")
check("BRCV interrupted by close: HVER immediately", st == "OK", ln)
st, ln = d.cmd("HVER")
check("HVER again", st == "OK", ln)

# 5) DTR トグル繰返し中のコマンド
ok = True
for i in range(20):
    d.s.dtr = bool(i & 1)
    st, _ = d.cmd("HVER")
    ok &= st == "OK"
d.s.dtr = True
check("DTR toggling x20", ok)

# 6) 応答を読まずに大量コマンド (TX満杯で Core1 待ち) -> まとめて読む
d.cmd("SPON", timeout=3)
d.write(b"SDMP,4000,100\r\n" * 200)
time.sleep(3)
buf = b""
t_end = time.time() + 15
while time.time() < t_end:
    buf += d.s.read(1 << 16)
    if buf.count(b"OK\n") >= 200:
        break
check("200x SDMP without reading", buf.count(b"OK\n") == 200, buf.count(b"OK\n"))

# 7) Break信号
d.s.send_break(0.05)
time.sleep(0.2)
st, ln = d.cmd("HVER")
check("HVER after BREAK", st == "OK", ln)

# 8) 不正文字/空行/カンマだけ
d.write(b"\r\n\r\n,,,,\r\n\x00\x01\x02\r\n")
time.sleep(0.3)
d.drain()
st, ln = d.cmd("HVER")
check("garbage lines then HVER", st == "OK", ln)

d.cmd("SPOFF", timeout=3)
d.close()
print(f"SUMMARY {sum(r[1] for r in results)}/{len(results)} passed")
