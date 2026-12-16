"""コマンドキュー(2048)を溢れさせる試験: 遅いコマンドを大量に一括送信し、全件実行されるか."""
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev  # noqa: E402

N = int(sys.argv[1]) if len(sys.argv) > 1 else 3000
d = Dev()
d.cmd("SPON", timeout=3)
# 0.5ms wait + end
scr = bytes([5, 0x01, 0xF4, 0, 0xFF, 0, 0, 0])
d.write(b"BRCV,4000,8\r\n" + scr)
print("BRCV", d.read_status())
payload = b"BSCR,4000\r\n" * N + b"HVER\r\n"
t = time.time()
d.write(payload)
buf = b""
t_end = time.time() + 60
while time.time() < t_end:
    buf += d.s.read(65536)
    if b"FIRMWARE VER" in buf and buf.rstrip().endswith(b"OK"):
        break
txt = buf.decode(errors="replace")
oks = txt.count("OK\n")
drops = txt.count("Buffer full")
print(f"sent={N} OK={oks} (expect {N + 1}) dropped_msgs={drops} elapsed={time.time() - t:.1f}s")
st, ln = d.cmd("HVER")
print("HVER after:", st)
d.cmd("SPOFF", timeout=3)
d.close()
print("RESULT", "PASS" if oks == N + 1 and drops == 0 and st == "OK" else "FAIL")
