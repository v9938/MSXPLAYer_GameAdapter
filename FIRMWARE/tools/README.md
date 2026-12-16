# FIRMWARE/tools 実機検証ツール

MSXPLAYer_CR（ILF ROM Cassette Reader V2）のFWを実機で検証するツール一式。

- 手順と判定基準は`../verify_scenario/`のmdにある。
- 本ツールは、その試験内容の定義そのものである。文書と食い違う場合はスクリプトを正とする。

## 構成

| フォルダ | 内容 |
|---|---|
| `python/` | pyserialによる試験本体（`night_*.py`）と共通ライブラリ`night_lib.py` |
| `scripts/` | 書込み・リセット、反復実行、交互回帰（PowerShell 7） |
| `host/` | Issue #15再現などのWindows C++ツール。ソース、`.vcxproj`、ビルド済み`bin/*.exe` |
| `diag/` | 診断版FW（`-DMGA_DIAG=ON`）でだけ使う内部状態の読取り（OpenOCD） |
| `stress/` | ASCII8 Flash/SRAMストレス試験（**カセットのFlashを消去する**。専用カセットでのみ実施） |
| `logs/` | 実行時のログ出力先（Gitでは管理しない） |

## 必要環境

- Windows 10/11 x64、PowerShell 7（`pwsh`）
- Python 3 + pyserial（`python -m pip install pyserial`）
- Pico SDK 2.3.0のVS Code拡張環境。`%USERPROFILE%\.pico-sdk\`の下にOpenOCDとtoolchainがあること。書込み・診断で使う
- Raspberry Pi Debug Probe（SWD）。書込みと完全リセットで使う
- 試験用カセット: KOEIマッパーROM（読出しと、マッパー選択レジスタ6000h/7000hへの書込みだけを行う）

## 環境変数

| 変数 | 既定 | 用途 |
|---|---|---|
| `MGA_PORT` | `COM19` | 試験対象のCOMポート（本体は`VID_0B49&PID_26D2`）。`scripts\find_msxplayer_ports.ps1`で列挙できる |
| `MGA_REV` | `REV_F` | `night_func.py`の`HVER`で期待する基板（`REV_F`／`REV_B2`） |
| `MIX_EOL` | `crlf` | `night_mix.py`の改行（`mixed`でCRLF/LFを混在させる） |
| `MGA_DIAG_ELF` | `../build-diag/MSXPLAYer_CR.elf` | `diag/`が参照する診断版ELF |

## 実行例（`FIRMWARE`フォルダで実行）

```powershell
# 1. ビルド（リリース版）と書込み・完全リセット
cmake -S . -B build-rel -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build-rel
$env:MGA_PORT = "COM19"; $env:MGA_REV = "REV_F"
pwsh -NoProfile -File tools\scripts\flash_reset.ps1 -Program        # 最後に RESET_OK

# 2. 単体試験
foreach ($t in "night_func","night_review","night_abuse","night_combo2","night_script","night_extra","night_brcvto") {
  python "tools\python\$t.py"                                        # 各 SUMMARY n/n passed
}
python tools\python\night_qfull.py 3000                              # RESULT PASS
python tools\python\night_rmrd2m.py 2                                # RESULT PASS

# 3. Issue #15（束8）と混在負荷の交互回帰
pwsh -NoProfile -File tools\scripts\run_night_regress.ps1 -Cycles 3            # MGA_PORTを使う
pwsh -NoProfile -File tools\scripts\run_revb2_regress.ps1 -Port COM33 -Cycles 3 # ポートを明示する場合
```

## 安全上の注意

- `_FFU`と`FTEST`は、どの試験からも送らない。
- slot1（カセット）への書込みは、マッパー選択レジスタだけにしている。任意アドレスの書込みはslot2（未装着）へ、IO書込みはFFFFhだけへ行う。
- 書込み後にOpenOCDの`reset`だけで済ませると、Core1が起動しないことがある。必ず`scripts\flash_reset.ps1`（watchdogによる完全リセット）を使う。
- 試験が動いているかは、電源LEDではなく出力で判断する（束8はスロット電源OFFで行う）。
- `stress\`はカセットのFlashを消去する。KOEIなどの保存用カセットでは実行しない。

## host/ のビルド

ビルド済みの`bin\*.exe`を同梱している。作り直す場合は、Visual Studio 2019以降（v142、x64 Release）で`.vcxproj`をビルドする。出力先は`host\bin\`。

```
msbuild host\mga_stall_repro.vcxproj /p:Configuration=Release /p:Platform=x64
```

| 実行ファイル | 用途 |
|---|---|
| `mga_stall_repro.exe <COM> 8 <秒> [--hold-stall]` | Issue #15の束8再現 |
| `mga_stall_repro_reader.exe` | 受信スレッドを独立させた比較版 |
| `issue_regression.exe --issue <4-13> --com <COM> --phase after [--run]` | Issue #4〜#13の個別回帰。`--run`なしでは計画を表示するだけ |
| `rmrd_session_probe.exe <COM> <出力prefix> [--run]` | RMRDのセッション比較 |

## diag/（診断版FWが必要）

`cmake -S . -B build-diag -G Ninja -DMGA_DIAG=ON`でビルドしたELFを書き込んで使う。

| ファイル | 用途 |
|---|---|
| `run_repro_catch.ps1` | 束8を反復し、停止したら非haltで内部状態を採取する |
| `mga_peek.ps1` | 処理位置カウンタ、送信キュー、mutex、EP2 BUFCTRLの非halt読取り |
| `mga_halt.ps1` | 両コアのPC/LR/SPを短時間haltして採取し、再開する |
| `*.tcl` | Issue #15調査で使ったOpenOCDの補助。アドレスは調査時のビルドに依存するため、現行版では`mga_peek.ps1`を優先する |
