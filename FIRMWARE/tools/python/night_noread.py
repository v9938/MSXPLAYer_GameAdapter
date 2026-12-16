"""ホストが応答を読まない間にBRCV本体を送れるか (双方向同時のフロー制御試験)."""
import os
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev  # noqa: E402

out_len = int(sys.argv[1], 0) if len(sys.argv) > 1 else 0x8000
in_len = int(sys.argv[2], 0) if len(sys.argv) > 2 else 0x2000
d = Dev()
d.s.write_timeout = 10
d.cmd("SPON", timeout=3)
d.cmd("RMSET,7000,8000,2000")
banks = out_len // 0x2000
body = bytes((i * 7) & 0xff for i in range(in_len))
t = time.time()
d.write(f"RMRD,0,{banks:X}\r\n".encode())
time.sleep(0.5)                      # デバイス出力をホスト側で滞留させる
res = {}


def writer():
    try:
        d.write(f"BRCV,0,{in_len:X}\r\n".encode() + body + b"BSND,0,10\r\n")
        res["w"] = "ok %.2fs" % (time.time() - t)
    except Exception as e:  # noqa: BLE001
        res["w"] = "EXC " + repr(e)


th = threading.Thread(target=writer)
th.start()
th.join(12)
print("write:", res.get("w", "still blocked after 12s"))
buf = b""
t_end = time.time() + 10
while time.time() < t_end:
    buf += d.s.read(65536)
    if buf.count(b"OK\n") >= 3:
        break
print("received", len(buf), "OKs", buf.count(b"OK\n"), "expect >=", out_len + 0x10)
th.join(15)
print("write(final):", res.get("w"))
d.cmd("SPOFF", timeout=3)
d.close()
