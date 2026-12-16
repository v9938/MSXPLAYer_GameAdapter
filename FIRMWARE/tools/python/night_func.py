"""MSXPLAYer_CR 機能・境界値試験 (REV_F / KOEI カセット前提).

安全方針:
  - メモリ書込みはslot2(カセット未選択)へ。slot1への書込みはマッパー選択(6000h/7000h)のみ。
  - IO書込みはFFFFhのみ。
  - _FFU / FTEST は実行しない。
"""
import os
import random
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from night_lib import Dev, djb2x  # noqa: E402

results = []


def check(name, cond, detail=""):
    results.append((name, bool(cond), detail))
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "  :: " + str(detail)[:300]), flush=True)
    return cond


def brcv(d, addr, data, eol=None):
    eol = d.eol if eol is None else eol
    d.write(f"BRCV,{addr:X},{len(data):X}".encode() + eol + data)
    return d.read_status(timeout=5)


def bsnd(d, addr, length):
    return d.bin_cmd(f"BSND,{addr:X},{length:X}", length)


def main():
    d = Dev()
    random.seed(1234)

    st, ln = d.cmd("HVER")
    rev = os.environ.get("MGA_REV", "REV_F")        # 試験対象の基板リビジョン(REV_F / REV_B2)
    check(f"HVER {rev}", st == "OK" and any(x.strip().endswith(rev) for x in ln if "HARDWARE VER" in x), ln)
    st, ln = d.cmd("HINF")
    check("HINF", st == "OK" and any(x.startswith("SLOTNUM") for x in ln), ln)
    st, ln = d.cmd("SCHK")
    check("SCHK cassette inserted", st == "OK" and "0010" in ln, ln)
    st, ln = d.cmd("XYZW")
    check("unknown command reported", st.startswith("Unknown command"), (st, ln))
    st, ln = d.cmd("hver")
    check("lowercase command", st == "OK", ln)
    d.cmd("SPOFF", timeout=3)

    # ---- 電源OFF時のスロットアクセス
    for c in ["SMRD,0", "SMMR,0", "IORD,FFFF", "SMTR,0,10,0", "SMTH,0,10,0"]:
        st, ln = d.cmd(c)
        check(f"power-off {c} -> FAIL", st == "FAIL", (st, ln))

    st, _ = d.cmd("SPON", timeout=3)
    check("SPON", st == "OK")

    # ---- BRCV/BSND 往復 (境界値)
    for addr, n in [(0, 1), (0, 0x40), (0x123, 0x3ff), (0, 0x10000), (0xFFFF, 1), (0xFFC0, 0x40), (0x8000, 0x8000)]:
        data = bytes(random.getrandbits(8) for _ in range(n))
        st, _ = brcv(d, addr, data)
        st2, back = bsnd(d, addr, n)
        check(f"BRCV/BSND {addr:X},{n:X}", st == "OK" and st2 == "OK" and back == data,
              (st, st2, len(back), back[:8].hex(), data[:8].hex()))
    st, _ = d.cmd("BRCV,FFFF,2")
    check("BRCV overflow end -> FAIL", st == "FAIL", st)
    st, ln = d.cmd("BSND,FFFF,2")
    check("BSND overflow end -> FAIL", st == "FAIL", (st, ln))

    # ---- 改行コード別、本体先頭が改行文字のケース
    for eol in [b"\n", b"\r", b"\r\n", b"\n\r"]:
        for first in [b"\n", b"\r", b"A"]:
            d.eol = eol
            d.cmd("HVER")              # ホストの改行コードを学習させる(実運用と同じく一貫した改行)
            d.eol = b"\r\n"
            data = first + bytes(random.getrandbits(8) for _ in range(31))
            st, _ = brcv(d, 0x200, data, eol=eol)
            d.eol = eol
            st2, back = bsnd(d, 0x200, len(data))
            d.eol = b"\r\n"
            check(f"BRCV eol={eol!r} first={first!r}", st == "OK" and back == data,
                  (st, st2, back[:4].hex(), data[:4].hex()))
    # 改行種別を切り替えた直後
    for seq in [(b"\r\n", b"\n"), (b"\r\n", b"\r"), (b"\n", b"\r\n")]:
        d.eol = seq[0]
        d.cmd("HVER")
        d.eol = seq[1]
        data = b"\r\n" + bytes(30)
        st, _ = brcv(d, 0x300, data)
        st2, back = bsnd(d, 0x300, len(data))
        d.eol = b"\r\n"
        check(f"BRCV eol switch {seq[0]!r}->{seq[1]!r}", st == "OK" and back == data, (st, back[:4].hex()))

    # ---- BRCV 長さ0
    d.write(b"BRCV,0,0\r\n")
    st, ln = d.read_status(timeout=1.5)
    check("BRCV length 0 completes without extra byte", st == "OK", (st, ln))
    d.drain()

    # ---- BCLR
    brcv(d, 0, bytes(0x100))
    st, _ = d.cmd("BCLR,10,20,AA")
    _, back = bsnd(d, 0, 0x40)
    check("BCLR range", st == "OK" and back == bytes(0x10) + b"\xaa" * 0x20 + bytes(0x10), back.hex())
    st, _ = d.cmd("BCLR,FFF0,100,55")
    _, back = bsnd(d, 0xFFE0, 0x20)
    check("BCLR clipped at end", st == "OK" and back[16:] == b"\x55" * 16, back.hex())
    st, _ = d.cmd("BCLR,10000,1")
    check("BCLR start 10000 -> FAIL", st == "FAIL", st)

    # ---- BDMP
    brcv(d, 0, bytes(range(256)))
    st, ln = d.cmd("BDMP,0,20")
    check("BDMP 2 lines", st == "OK" and len([x for x in ln if x.startswith("0000")]) == 2
          and "00 01 02 03" in ln[0], ln)
    st, ln = d.cmd("BDMP,FFF0,100")
    check("BDMP clipped at end", st == "OK" and len([x for x in ln if x.strip()]) == 1, ln)

    # ---- SMRD / SDMP / SMTR / SMTH 整合
    d.cmd("SMWR,6000,0,1")
    st, ln = d.cmd("SMTR,4000,100,1000")
    _, ref = bsnd(d, 0x1000, 0x100)
    check("SMTR", st == "OK" and len(ref) == 0x100, st)
    st, ln = d.cmd("SMRD,4010")
    check("SMRD == SMTR", st == "OK" and ln and ln[-1].strip().endswith(f"{ref[0x10]:02x}"), (ln, ref[0x10]))
    st, ln = d.cmd("SMMR,4010")
    check("SMMR == SMTR", st == "OK" and ln and ln[-1].strip().endswith(f"{ref[0x10]:02x}"), (ln, ref[0x10]))
    st, ln = d.cmd("SDMP,4000,20")
    hexs = " ".join(f"{b:02X}" for b in ref[:16])
    check("SDMP == SMTR", st == "OK" and hexs in ln[0], (ln, hexs))
    st, ln = d.cmd("MDMP,4000,20")
    check("MDMP == SMTR", st == "OK" and hexs in ln[0], (ln, hexs))
    st, ln = d.cmd("SMTH,4000,100,2000")
    check("SMTH hash", st == "OK" and ln and ln[-1].strip() == f"0100 : {djb2x(ref):08x}", (ln, f"{djb2x(ref):08x}"))
    st, ln = d.cmd("SMTH,4000,0,2000")
    check("SMTH length 0", st == "OK" and ln and ln[-1].strip() == "0000 : 00005381", ln)
    st, ln = d.cmd("SDMP,FFF0,100")
    check("SDMP clipped at FFFF", st == "OK" and len([x for x in ln if x.strip()]) == 1, ln)
    st, ln = d.cmd("SMRD,10000")
    check("SMRD 10000 -> FAIL", st == "FAIL", st)

    # ---- 第4引数(Slot/Mode)の解釈
    st, ln = d.cmd("SMTR,4000,10,0,3")
    check("SMTR 4th arg slot=3 -> FAIL", st == "FAIL", (st, ln))
    st, ln = d.cmd("SMTH,4000,100,2000,1")
    check("SMTH 4th arg slot=1", st == "OK" and ln and ln[-1].strip() == f"0100 : {djb2x(ref):08x}", ln)
    st, ln = d.cmd("SMTH,4000,100,2000,2")
    check("SMTH 4th arg slot=2 reads no cassette (FF)", st == "OK" and ln and
          ln[-1].strip() == f"0100 : {djb2x(b'\xff' * 0x100):08x}", ln)

    # ---- slot2(未装着)への書込み系
    st, _ = d.cmd("SMWR,8000,55,2")
    check("SMWR slot2", st == "OK")
    st, _ = d.cmd("SMTW,8000,100,0,2")
    check("SMTW slot2", st == "OK")
    st, _ = d.cmd("SMWR,8000,100,2")
    check("SMWR data 100 -> FAIL", st == "FAIL", st)
    st, _ = d.cmd("SSEL,3")
    check("SSEL 3 -> FAIL", st == "FAIL")
    st, _ = d.cmd("SSEL,2")
    st, ln = d.cmd("SMRD,4000")
    check("SSEL 2 default slot -> FF", st == "OK" and ln and ln[-1].strip().endswith("ff"), ln)
    d.cmd("SSEL,1")

    # ---- IO
    st, ln = d.cmd("IORD,FFFF")
    check("IORD", st == "OK", ln)
    st, _ = d.cmd("IOWR,FFFF,0")
    check("IOWR", st == "OK")
    st, _ = d.cmd("IOTR,FFFF,10,100")
    check("IOTR", st == "OK", st)
    st, _ = d.cmd("IOTW,FFFF,10,100")
    check("IOTW", st == "OK", st)
    st, _ = d.cmd("IOTR,FFF0,10,100,1")
    check("IOTR mode1", st == "OK", st)

    # ---- HSET
    for c, exp in [("HSET,0,0", "OK"), ("HSET,1,64", "OK"), ("HSET,2,12", "OK"), ("HSET,3,0", "OK"), ("HSET,9,1", "FAIL")]:
        st, _ = d.cmd(c)
        check(c, st == exp, st)
    st, ln = d.cmd("HINF")
    check("HINF after HSET", "RDWAIT,100" in ln and "WRWAIT,18" in ln, ln)

    # ---- LED
    for c in ["LEDRDY,1,2,3", "LEDPON", "LEDACC,40,7,7", "LEDRDY"]:
        st, _ = d.cmd(c)
        check(c, st == "OK", st)

    # ---- ERROFF / ERRON / HSTS
    d.cmd("ERROFF")
    d.write(b"SSEL,1\r\nSSEL,1\r\nSSEL,9\r\n")
    time.sleep(0.3)
    st, ln = d.cmd("ERRON")
    check("ERRON counts", st == "FAIL" and "PASS : 3" in ln and "FAIL : 1" in ln, (st, ln))
    st, ln = d.cmd("HSTS")
    check("HSTS", st == "OK", (st, ln))

    # ---- RMSET/RMRD
    st, _ = d.cmd("RMSET,7000,8000,2000")
    check("RMSET", st == "OK")
    st, data = d.bin_cmd("RMRD,0,4", 0x8000)
    check("RMRD 4 banks", st == "OK" and len(data) == 0x8000, (st, len(data)))
    ok = True
    for b in range(4):
        d.cmd(f"SMWR,7000,{b:X},1")
        st, ln = d.cmd("SMTH,8000,2000,0")
        ok &= bool(ln) and ln[-1].strip() == f"2000 : {djb2x(data[b * 0x2000:(b + 1) * 0x2000]):08x}"
    check("RMRD == SMWR bank + SMTH", ok)
    st, data = d.bin_cmd("RMRD,0,0", 0)
    check("RMRD 0 banks", st == "OK" and data == b"", st)
    for c in ["RMRD,FF,2", "RMRD,0,101", "RMSET,7000,8000,0", "RMSET,7000,8000"]:
        st, _ = d.cmd(c)
        check(c + " -> FAIL", st == "FAIL", st)
    st, _ = d.cmd("RMSET,7000,8000,3FF")
    st, data = d.bin_cmd("RMRD,0,3", 0x3FF * 3)
    check("RMRD non-1024 bank size", st == "OK" and len(data) == 0xBFD, (st, len(data)))
    leftover = d.drain()
    check("RMRD no excess bytes", leftover == b"", leftover[:40])

    # ---- BSCR
    def script(ops):
        return b"".join(bytes([op, a >> 8, a & 0xff, v]) for op, a, v in ops)
    scr = script([(0, 0, 0), (1, 0x4010, 0), (0x0B, 0x5000, 0), (0xFF, 0, 0)])
    brcv(d, 0x4000, scr)
    st, _ = d.cmd("BSCR,4000")
    _, back = bsnd(d, 0x5000, 1)
    check("BSCR read+push", st == "OK" and back == bytes([ref[0x10]]), (st, back.hex()))
    scr = script([(1, 0x4010, 0), (6, 0, ref[0x10] ^ 0xff), (0x0A, 0, 0xFE), (0xFF, 0, 0)])
    brcv(d, 0x4000, scr)
    d.cmd("LSCR,20")
    t = time.time()
    st, _ = d.cmd("BSCR,4000")
    check("BSCR loop-out with LSCR", st == "FAIL", st)
    d.cmd("LSCR")
    scr = script([(1, 0x4010, 0), (6, 0, ref[0x10]), (0xFE, 0, 0), (0xFF, 0, 0)])
    brcv(d, 0x4000, scr)
    st, _ = d.cmd("BSCR,4000")
    check("BSCR compare match skips abort", st == "OK", st)
    brcv(d, 0x4000, script([(0xFE, 0, 0)]))
    st, _ = d.cmd("BSCR,4000")
    check("BSCR abort", st == "FAIL", st)
    brcv(d, 0x4000, script([(0x77, 0, 0)]))
    st, _ = d.cmd("BSCR,4000")
    check("BSCR invalid op", st == "FAIL", st)
    brcv(d, 0x4000, script([(5, 0xC350, 0), (0xFF, 0, 0)]))
    t = time.time()
    st, _ = d.cmd("BSCR,4000")
    dt = time.time() - t
    check("BSCR wait 50ms", st == "OK" and 0.045 < dt < 0.5, dt)
    brcv(d, 0x4000, script([(2, 0x8000, 0x12), (4, 0xFFFF, 0), (3, 0xFFFF, 0), (0xFF, 0, 0)]))
    st, _ = d.cmd("BSCR,4000,2")
    check("BSCR write slot2 + IO", st == "OK", st)
    st, _ = d.cmd("BSCR,10000")
    check("BSCR 10000 -> FAIL", st == "FAIL", st)
    brcv(d, 0xFFF8, script([(0, 0, 0), (0, 0, 0)]))
    st, _ = d.cmd("BSCR,FFF8")
    check("BSCR runs to end of buffer", st == "OK", st)

    # ---- 負値・巨大値パラメータ (メモリ破壊防止)
    for c in ["BCLR,FFFFFFF0,10,0", "SMTR,4000,10,FFFFFFF0", "BSND,FFFFFFF0,10", "BRCV,FFFFFFF0,10",
              "SMTW,8000,10,FFFFFFF0,2", "IOTR,FFFF,10,FFFFFFF0"]:
        st, ln = d.cmd(c, timeout=2)
        check(f"negative buffer address {c} -> FAIL", st == "FAIL", (st, ln))
        d.drain()
    st, ln = d.cmd("HVER")
    check("alive after negative params", st == "OK", ln)

    # ---- 行オーバーフロー
    d.write(b"Z" * 2047 + b"HVER\r\n")
    st, ln = d.read_status(timeout=2)
    check("overlong line not executed as suffix", st != "OK", (st, ln[:3]))
    d.drain()
    st, ln = d.cmd("HVER")
    check("alive after overlong line", st == "OK", ln)

    d.cmd("SPOFF", timeout=3)
    d.close()
    npass = sum(1 for r in results if r[1])
    print(f"SUMMARY {npass}/{len(results)} passed")
    for r in results:
        if not r[1]:
            print("  FAILED:", r[0], "::", str(r[2])[:200])


if __name__ == "__main__":
    main()
