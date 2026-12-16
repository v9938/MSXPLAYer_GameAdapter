"""ランダムなコマンド混在負荷試験 (パイプライン送信). 応答の順序・内容・バイナリ一致を検証.

使い方: python night_mix.py [秒数] [inflight] [seed]
安全: slot1は読出しとマッパー選択(7000h)のみ、書込みはslot2、IOはFFFFh。
"""
import collections
import os
import random
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev, djb2x  # noqa: E402

SECONDS = float(sys.argv[1]) if len(sys.argv) > 1 else 300
INFLIGHT = int(sys.argv[2]) if len(sys.argv) > 2 else 6
SEED = int(sys.argv[3]) if len(sys.argv) > 3 else int(time.time())
rnd = random.Random(SEED)
t0 = time.time()

d = Dev()
d.cmd("SPON", timeout=3)
d.cmd("RMSET,7000,8000,2000")
# 参照データ: bank0..3 のROM内容
st, rom = d.bin_cmd("RMRD,0,4", 0x8000)
assert st == "OK" and len(rom) == 0x8000, st
d.cmd("SMWR,7000,0,1")
shadow = bytearray(0x10000)           # ホスト側で把握するバッファ内容
d.write(b"BRCV,0,10000\r\n" + bytes(shadow))
assert d.read_status(timeout=5)[0] == "OK"
bank = 0                               # slot1 8000h-9FFFhに見えているbank

# 期待値: (kind, extra)   kind: 'ok' | 'bin' (len, expected_bytes or None) | 'lines' (check func)
q = collections.deque()
rx = bytearray()
stats = collections.Counter()
errors = []


history = collections.deque(maxlen=12)
EOL = os.environ.get("MIX_EOL", "crlf")


def send(line, body=b""):
    if EOL == "mixed":
        eol = rnd.choice([b"\r\n", b"\r\n", b"\n"]) if not body else b"\r\n"
    else:
        eol = b"\r\n"
    history.append((round(time.time() - t0, 3), line, len(body), len(q)))
    wq.put(line.encode() + eol + body)


import queue  # noqa: E402
import threading  # noqa: E402

wq = queue.Queue()
write_err = []


def writer():
    while True:
        b = wq.get()
        if b is None:
            return
        try:
            d.write(b)
        except Exception as e:  # noqa: BLE001
            write_err.append(repr(e))
            return


threading.Thread(target=writer, daemon=True).start()


def gen():
    global bank
    k = rnd.randrange(14)
    if k == 0:
        a = rnd.randrange(0, 0x10000 - 1); n = rnd.randint(1, min(0x2000, 0x10000 - a))
        data = bytes(rnd.getrandbits(8) for _ in range(n))
        shadow[a:a + n] = data
        send(f"BRCV,{a:X},{n:X}", data); q.append(("ok", "BRCV"))
    elif k == 1:
        a = rnd.randrange(0, 0x10000 - 1); n = rnd.randint(1, min(0x1800, 0x10000 - a))
        send(f"BSND,{a:X},{n:X}"); q.append(("bin", (n, bytes(shadow[a:a + n]), "BSND")))
    elif k == 2:
        b = rnd.randrange(4); n = rnd.randint(1, 3)
        b = min(b, 4 - n)
        send(f"RMRD,{b:X},{n:X}")
        q.append(("bin", (0x2000 * n, rom[b * 0x2000:(b + n) * 0x2000], "RMRD")))
        bank = b + n - 1
    elif k == 3:
        off = rnd.randrange(0, 0x2000 - 0x100); n = rnd.randint(1, 0x100); ba = rnd.randrange(0, 0x10000 - n)
        shadow[ba:ba + n] = rom[bank * 0x2000 + off: bank * 0x2000 + off + n]
        send(f"SMTH,{0x8000 + off:X},{n:X},{ba:X}")
        h = djb2x(rom[bank * 0x2000 + off: bank * 0x2000 + off + n])
        q.append(("lines", (f"{n:04x} : {h:08x}", "SMTH")))
    elif k == 4:
        off = rnd.randrange(0, 0x2000)
        send(f"SMRD,{0x8000 + off:X}")
        q.append(("lines", (f"{0x8000 + off:04x} : {rom[bank * 0x2000 + off]:02x}", "SMRD")))
    elif k == 5:
        off = rnd.randrange(0, 0x2000 - 0x40) & ~0xF
        send(f"SDMP,{0x8000 + off:X},40")
        exp = " ".join(f"{x:02X}" for x in rom[bank * 0x2000 + off: bank * 0x2000 + off + 16])
        q.append(("lines", (exp, "SDMP")))
    elif k == 6:
        a = rnd.randrange(0, 0x10000 - 0x20) & ~0xF
        send(f"BDMP,{a:X},20")
        exp = " ".join(f"{x:02X}" for x in shadow[a:a + 16])
        q.append(("lines", (exp, "BDMP")))
    elif k == 7:
        a = rnd.randrange(0, 0x10000); n = rnd.randint(0, 0x400); v = rnd.getrandbits(8)
        end = min(a + n, 0x10000)
        shadow[a:end] = bytes([v]) * (end - a)
        send(f"BCLR,{a:X},{n:X},{v:X}"); q.append(("ok", "BCLR"))
    elif k == 8:
        send(rnd.choice(["HVER", "HINF", "HSTS", "SCHK"]))
        q.append(("ok", "INFO"))
    elif k == 9:
        send(f"SMWR,{rnd.randrange(0x8000, 0xC000):X},{rnd.getrandbits(8):X},2"); q.append(("ok", "SMWR2"))
    elif k == 10:
        n = rnd.randint(1, 0x100); ba = rnd.randrange(0, 0x10000 - n)
        send(f"SMTW,{rnd.randrange(0x8000, 0xA000):X},{n:X},{ba:X},2"); q.append(("ok", "SMTW2"))
    elif k == 11:
        send(rnd.choice(["IORD,FFFF", "IOWR,FFFF,0", "IOTW,FFFF,10,0"]))
        q.append(("ok", "IO"))
    elif k == 12:
        # BSCR: Read slot1 + PUSH -> 結果をshadowに反映
        sa = 0xF000 + rnd.randrange(0, 0x40) * 0x10
        off = rnd.randrange(0, 0x2000); dst = 0xE000 + rnd.randrange(0, 0x1000)
        scr = bytes([1, (0x8000 + off) >> 8, (0x8000 + off) & 0xff, 0, 0x0B, dst >> 8, dst & 0xff, 0, 0xFF, 0, 0, 0])
        shadow[sa:sa + 12] = scr
        shadow[dst] = rom[bank * 0x2000 + off]
        send(f"BRCV,{sa:X},C", scr); q.append(("ok", "BRCV"))
        send(f"BSCR,{sa:X},1"); q.append(("ok", "BSCR"))
    else:
        b = rnd.randrange(4)
        send(f"SMWR,7000,{b:X},1"); q.append(("ok", "BANK")); bank = b
    stats["sent"] += 1


def pop_line():
    i = rx.find(b"\n")
    if i < 0:
        return None
    ln = bytes(rx[:i]).decode(errors="replace").rstrip("\r")
    del rx[:i + 1]
    return ln


pending_lines = []


def consume():
    """rxから期待値の先頭を可能な限り消化."""
    while q:
        kind, extra = q[0]
        if kind == "bin":
            n, exp, name = extra
            if len(rx) < n:
                return
            data = bytes(rx[:n]); del rx[:n]
            if data != exp:
                fd = next((i for i in range(n) if data[i] != exp[i]), None)
                nd = sum(1 for i in range(n) if data[i] != exp[i])
                info = f"{name} mismatch len={n} first_diff={fd} ndiff={nd} got={data[fd:fd+16].hex()} exp={exp[fd:fd+16].hex()}"
                if name == "RMRD":
                    blk = data[fd & ~0x1fff:(fd & ~0x1fff) + 0x2000]
                    info += " same_as_bank=" + str([b for b in range(4) if rom[b*0x2000:(b+1)*0x2000] == blk])
                    sub = data[fd:fd + 32]
                    info += " found_in_rom_at=" + str(rom.find(sub))
                errors.append(info)
                with open(os.path.join(os.path.dirname(__file__), "..", "logs", f"mix_bad_{name}_{int(time.time())}.bin"), "wb") as f:
                    f.write(data)
                with open(os.path.join(os.path.dirname(__file__), "..", "logs", f"mix_exp_{name}_{int(time.time())}.bin"), "wb") as f:
                    f.write(exp)
                # 欠落か置換かの判定: 差分位置以降の受信データが期待値の何バイト先と一致するか
                for shift in range(1, 4096):
                    if data[fd:fd + 64] == exp[fd + shift:fd + shift + 64]:
                        errors.append(f"  -> received data matches expected shifted by +{shift} bytes (lost bytes)")
                        break
            q[0] = ("ok", name)
            continue
        ln = pop_line()
        if ln is None:
            return
        if ln in ("OK", "FAIL"):
            q.popleft()
            if ln != "OK" and extra not in ("INFO",):
                errors.append(f"{extra if kind == 'ok' else extra[1]} -> {ln}")
            if kind == "lines":
                exp, name = extra
                if not any(exp in x for x in pending_lines):
                    errors.append(f"{name} expected '{exp}' got {pending_lines[:3]}")
            stats["done"] += 1
            pending_lines.clear()
        else:
            pending_lines.append(ln)


last = time.time()
while time.time() - t0 < SECONDS or q:
    if time.time() - t0 < SECONDS and len(q) < INFLIGHT:
        gen()
        continue
    chunk = d.s.read(65536)
    if chunk:
        rx += chunk
        last = time.time()
        consume()
    elif q and time.time() - last > 8:
        head = q[0]
        errors.append(f"TIMEOUT waiting {head[0]} {str(head[1])[:60]} rx_len={len(rx)} rx_tail={bytes(rx[-60:])!r}")
        import subprocess
        try:
            diag = subprocess.run(["pwsh", "-NoProfile", "-File", os.path.join(os.path.dirname(__file__), "..", "diag", "mga_peek.ps1")],
                                  capture_output=True, text=True, timeout=90)
            errors.append("DIAG " + diag.stdout.replace("\n", " | ") + " ERR:" + diag.stderr[-200:])
        except Exception as e:  # noqa: BLE001
            errors.append("DIAG EXC " + repr(e))
        try:
            hd = subprocess.run(["pwsh", "-NoProfile", "-File", os.path.join(os.path.dirname(__file__), "..", "diag", "mga_halt.ps1")],
                                capture_output=True, text=True, timeout=90)
            errors.append("HALT " + hd.stdout.replace("\n", " | "))
        except Exception as e:  # noqa: BLE001
            errors.append("HALT EXC " + repr(e))
        more = d.s.read(65536)
        errors.append(f"after diag rx +{len(more)} bytes")
        errors.append("HISTORY " + str(list(history)))
        break
    if write_err:
        errors.append("WRITE " + write_err[0])
        break
    if len(errors) > 20:
        break

wq.put(None)
time.sleep(0.2)
d.cmd("SPOFF", timeout=3)
d.close()
print(f"seed={SEED} sent={stats['sent']} done={stats['done']} elapsed={time.time() - t0:.0f}s errors={len(errors)}")
for e in errors[:20]:
    print("  ERR", e)
print("RESULT", "PASS" if not errors else "FAIL")
