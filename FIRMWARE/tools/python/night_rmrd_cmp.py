"""RMRDの取得データを単独で繰返し比較し、デバイス側(読出し)とUSB経路のどちらが原因か切り分ける."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev  # noqa: E402

mode = sys.argv[1] if len(sys.argv) > 1 else "plain"
N = int(sys.argv[2]) if len(sys.argv) > 2 else 30
d = Dev()
d.cmd("SPON", timeout=3)
d.cmd("RMSET,7000,8000,2000")
st, ref = d.bin_cmd("RMRD,0,4", 0x8000)
bad = 0
for i in range(N):
    if mode == "plain":
        st, data = d.bin_cmd("RMRD,0,4", 0x8000)
    elif mode == "pipe":        # RMRDの直後に別コマンドを即送信 (応答を待たない)
        d.write(b"RMRD,0,4\r\nHVER\r\nSMRD,8000\r\n")
        t_end = time.time() + 5
        data = b""
        while len(data) < 0x8000 and time.time() < t_end:
            data += d.s.read(0x8000 - len(data))
        d.drain(0.3)
    elif mode == "brcv":        # RMRDの直後にBRCVを送る (Core0のBRCV受信とCore1の送信が並走)
        body = bytes(0x800)
        d.write(b"RMRD,0,4\r\nBRCV,0,800\r\n" + body)
        t_end = time.time() + 5
        data = b""
        while len(data) < 0x8000 and time.time() < t_end:
            data += d.s.read(0x8000 - len(data))
        d.drain(0.3)
    if data != ref:
        bad += 1
        fd = next((k for k in range(min(len(data), len(ref))) if data[k] != ref[k]), None)
        print(f"  iter {i}: mismatch len={len(data)} first_diff={fd}")
print(f"mode={mode} bad={bad}/{N}")
d.cmd("SPOFF", timeout=3)
d.close()
