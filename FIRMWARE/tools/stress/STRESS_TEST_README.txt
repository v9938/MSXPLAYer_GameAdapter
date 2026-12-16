MSXPLAYer ASCII8 Flash/SRAM Stress Test

Requirements:
- Windows 10/11 x64
- PowerShell 5.1 or later
- MSXPLAYer connected by USB CDC
- ASCII8 Flash/SRAM cartridge installed

Quick smoke test (3 loops):
  run_ascii8_smoke.bat

One-hour stress test:
  run_ascii8_one_hour.bat

Port selection:
- If no COM port is specified, MSXPLAYer ports are detected automatically.
- If one device is found, it is selected automatically.
- If multiple devices are found, select one by number.
- A specified COM port is used directly:
  run_ascii8_one_hour.bat COM19 lf

Line ending argument:
  lf    LF only (default)
  cr    CR only
  crlf  CR followed by LF
  lfcr  LF followed by CR

Examples:
  run_ascii8_one_hour.bat COM19 lf
  run_ascii8_one_hour.bat COM19 cr
  run_ascii8_one_hour.bat COM19 crlf
  run_ascii8_one_hour.bat COM19 lfcr

WARNING:
- The test erases and rewrites the cartridge Flash at startup.
- All existing Flash contents in the selected cartridge are destroyed.
- The test writes random data to SRAM.
- Do not disconnect the device during Flash programming.

Test sequence:
1. Identify the MSXPLAYer with HINF/HVER.
2. Turn slot power on.
3. Erase the ASCII8 Flash.
4. Generate and program 256 KiB random Flash data once.
5. Read and verify the complete Flash once.
6. Repeat until the requested duration expires:
   - Select each ASCII8 Flash bank and verify all 256 KiB.
   - Transfer 8 KiB random data with BRCV.
   - Select the ASCII8 SRAM bank.
   - Write/read/verify SRAM.
7. Finish the current loop, turn slot power off, and exit.

Output files are created in the current directory:
  ascii8_stress_<COM>_<ending>.md
  ascii8_stress_<COM>_<ending>.log

Exit codes:
  0  PASS
  1  Test/data verification failure
  2  COM port open or device identification failure
