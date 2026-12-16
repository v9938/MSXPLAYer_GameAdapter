"""RMRD 2MiB(KOEI: RMSET,7000,8000,4000 / RMRD,0,80) をopen/close挟みで繰返し、時間とhash一致を確認."""
import hashlib
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev  # noqa: E402

N = int(sys.argv[1]) if len(sys.argv) > 1 else 3
ref = None
ok = True
for i in range(N):
    d = Dev()
    d.cmd("SPON", timeout=3)
    d.cmd("RMSET,7000,8000,4000")
    t = time.time()
    st, data = d.bin_cmd("RMRD,0,80", 0x200000, timeout=30)
    dt = time.time() - t
    h = hashlib.sha1(data).hexdigest()
    ref = ref or h
    same = (h == ref and len(data) == 0x200000 and st == "OK")
    ok &= same
    print(f"session {i + 1}: st={st} len={len(data)} t={dt:.3f}s sha1={h[:16]} {'SAME' if same else 'DIFF'}")
    d.cmd("SPOFF", timeout=3)
    d.close()
    time.sleep(1)
print("RESULT", "PASS" if ok else "FAIL")
