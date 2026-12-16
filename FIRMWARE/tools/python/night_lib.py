"""MSXPLAYer_CR 夜間試験用の共通ライブラリ (pyserial)."""
import os
import subprocess
import time

import serial

PORT = os.environ.get("MGA_PORT", "COM19")
OPENOCD = os.path.expandvars(r"%USERPROFILE%\.pico-sdk\openocd\0.12.0+dev")


def probe_reset():
    """Pico Probe経由でターゲットをリセットし、USB再列挙を待つ."""
    subprocess.run([os.path.join(OPENOCD, "openocd.exe"), "-s", os.path.join(OPENOCD, "scripts"),
                    "-f", "interface/cmsis-dap.cfg", "-f", "target/rp2350.cfg",
                    "-c", "adapter speed 5000", "-c", "init; reset run; exit"],
                   capture_output=True, timeout=60)
    for _ in range(40):
        time.sleep(0.5)
        try:
            s = serial.Serial(PORT, 115200, timeout=0.2)
            s.close()
            time.sleep(0.5)
            return True
        except serial.SerialException:
            pass
    return False


class Dev:
    def __init__(self, eol=b"\r\n", timeout=3.0):
        self.s = serial.Serial(PORT, 115200, timeout=0.05, write_timeout=30)
        self.s.dtr = True
        self.eol = eol
        self.timeout = timeout
        time.sleep(0.2)
        self.s.reset_input_buffer()

    def close(self):
        self.s.close()

    def write(self, data):
        self.s.write(data)

    def cmd(self, line, timeout=None, raw_body=None):
        """テキスト応答コマンドを送り、OK/FAILの行までを返す. 戻り (status, lines)."""
        self.s.write(line.encode() + self.eol + (raw_body or b""))
        return self.read_status(timeout)

    def read_status(self, timeout=None):
        t_end = time.time() + (timeout or self.timeout)
        buf = getattr(self, "_leftover", b"")
        self._leftover = b""
        first = True
        while time.time() < t_end:
            if not first or not buf:
                buf += self.s.read(4096)
            first = False
            lines = buf.decode(errors="replace").split("\n")
            for i, ln in enumerate(lines[:-1]):
                st = ln.strip()
                if st in ("OK", "FAIL", "Bad Parameter", "Unknow Error") or st.startswith("Unknown command"):
                    idx = 0
                    for _ in range(i + 1):
                        idx = buf.index(b"\n", idx) + 1
                    self._leftover = buf[idx:]
                    return st, [x.rstrip("\r") for x in lines[:i]]
        return "TIMEOUT", buf.decode(errors="replace").split("\n")

    def bin_cmd(self, line, length, timeout=None):
        """BSND/RMRD等: Lengthバイトのバイナリ+ステータス行を受信."""
        self.s.write(line.encode() + self.eol)
        t_end = time.time() + (timeout or max(self.timeout, length / 300000 + 3))
        data = getattr(self, "_leftover", b"")
        while len(data) < length and time.time() < t_end:
            data += self.s.read(length - len(data))
        self._leftover = data[length:]
        data = data[:length]
        st, lines = self.read_status(timeout=3)
        return st, data

    def drain(self, wait=0.3):
        time.sleep(wait)
        self._leftover = b""
        return self.s.read(1 << 20)


def djb2x(data, seed=0x5381):
    h = seed
    for b in data:
        h = (((h << 5) + h) ^ b) & 0xffffffff
    return h
