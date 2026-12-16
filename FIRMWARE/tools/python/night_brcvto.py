"""夜間試験3-10: BRCV中断(DTR OFF/BREAK/途切れタイムアウト/HSET,4)の試験."""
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


d = Dev()
st, ln = d.cmd("HINF")
check("HINF BRCVTO default 1000", "BRCVTO,1000" in ln, ln)

# 1) 途切れが設定より短い -> 正常完了
body = bytes(range(256)) * 2
d.write(b"BRCV,0,200\r\n" + body[:0x100])
time.sleep(0.5)
d.write(body[0x100:])
st, _ = d.read_status(timeout=3)
check("gap 500ms < 1000ms completes", st == "OK" and bsnd(d, 0, 0x200) == body, st)

# 2) 途切れが設定より長い -> FAIL、その後コマンドが通る
d.write(b"BRCV,0,200\r\n" + bytes(0x80))
t = time.time()
st, _ = d.read_status(timeout=4)
dt = time.time() - t
check("gap > 1000ms -> FAIL", st == "FAIL" and 0.9 < dt < 2.5, (st, dt))
time.sleep(1.2)                                       # 破棄期間(無通信1000ms)の終了待ち
st, ln = d.cmd("HVER")
check("HVER after timeout", st == "OK", (st, ln))

# 3) タイムアウト後に遅着した本体の残りを実行しない
d.write(b"BRCV,0,200\r\n" + bytes(0x80))
st, _ = d.read_status(timeout=4)
d.write(b"HVER\r\nBCLR,0,10,AA\r\n")                # 破棄期間中に届く => 実行されない
time.sleep(0.2)
late = d.s.read(4096)
time.sleep(1.2)
st2, ln = d.cmd("HVER")
data = bsnd(d, 0, 0x10)
check("late data discarded (not executed)", st == "FAIL" and b"FIRMWARE" not in late and st2 == "OK"
      and data != b"\xaa" * 16, (st, late[:60], st2, data.hex()))

# 4) HSET,4,0 で従来動作(待ち続ける、LFで埋めて完了)
st, _ = d.cmd("HSET,4,0")
st0, ln = d.cmd("HINF")
check("HSET,4,0 accepted", st == "OK" and "BRCVTO,0" in ln, ln)
d.write(b"BRCV,0,100\r\n" + bytes(0x80))
st, _ = d.read_status(timeout=2.5)
check("BRCVTO=0: no timeout", st == "TIMEOUT", st)
d.write(b"\n" * 0x80)
st, _ = d.read_status(timeout=3)
check("BRCVTO=0: padding completes", st == "OK", st)

# 5) HSET 範囲・既定へ戻す
st, _ = d.cmd("HSET,4,10000")
check("HSET,4,10000 -> FAIL", st == "FAIL", st)
d.cmd("HSET,4,C8")                                    # 200ms
d.write(b"BRCV,0,100\r\n" + bytes(0x10))
t = time.time()
st, _ = d.read_status(timeout=3)
check("BRCVTO=200ms", st == "FAIL" and time.time() - t < 1.0, (st, time.time() - t))
time.sleep(0.4)
d.cmd("HSET,4")
st, ln = d.cmd("HINF")
check("HSET,4 default restore", "BRCVTO,1000" in ln, ln)

# 6) 途中でclose(DTR OFF) -> 再接続後すぐHVER
d.write(b"BRCV,0,200\r\n" + bytes(0x80))
time.sleep(0.1)
d.close()
time.sleep(0.2)
d = Dev()
t = time.time()
st, ln = d.cmd("HVER", timeout=2)
check("close mid BRCV -> HVER immediately", st == "OK" and time.time() - t < 0.5, (st, time.time() - t))
data = bsnd(d, 0, 0x10)
check("BSND after reconnect", len(data) == 0x10)

# 7) BREAKで中断
d.write(b"BRCV,0,200\r\n" + bytes(0x80))
time.sleep(0.1)
d.s.send_break(0.05)
time.sleep(0.2)
d.drain()
st, ln = d.cmd("HVER", timeout=2)
check("BREAK mid BRCV -> HVER", st == "OK", (st, ln))
d.close()

# 8) DTRを使わないホスト: タイムアウトで復帰
s = serial.Serial()
s.port = PORT
s.baudrate = 115200
s.timeout = 0.1
s.dtr = False
s.rts = False
s.open()
time.sleep(0.3)
s.reset_input_buffer()
s.write(b"BRCV,0,200\r\n" + bytes(0x80))
time.sleep(0.2)
s.close()
time.sleep(0.2)
s.open()
time.sleep(1.6)                                       # タイムアウト(1s)+破棄期間
s.reset_input_buffer()
s.write(b"HVER\r\n")
time.sleep(0.5)
r = s.read(2000)
check("no-DTR host: recovered by timeout", b"FIRMWARE VER" in r, r)
s.close()

# 9) 正常系: 64KB BRCV/BSND一致
d = Dev()
big = bytes((i * 31 + 7) & 0xff for i in range(0x10000))
d.write(b"BRCV,0,10000\r\n" + big)
st, _ = d.read_status(timeout=5)
check("64KB BRCV with timeout enabled", st == "OK" and bsnd(d, 0, 0x10000) == big, st)

# 10) ERROFF中のタイムアウトはFAILとして集計
d.cmd("ERROFF")
d.write(b"BRCV,0,100\r\n" + bytes(0x10))
time.sleep(2.5)
st, ln = d.cmd("ERRON")
check("ERROFF: timeout counted as FAIL", st == "FAIL" and "FAIL : 1" in ln, (st, ln))
d.close()
print(f"SUMMARY {sum(r[1] for r in results)}/{len(results)} passed")
