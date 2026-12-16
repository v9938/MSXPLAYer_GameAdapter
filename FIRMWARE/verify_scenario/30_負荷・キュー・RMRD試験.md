# 30 負荷・コマンドキュー・RMRD試験

## A. コマンドキュー超過（`tools/python/night_qfull.py`、夜間試験3-4）

```powershell
python tools\python\night_qfull.py 3000
# 合格: sent=3000 OK=3001 (expect 3001) dropped_msgs=0 ... RESULT PASS
```

- 0.5msのWaitを入れたBSCRを3000件と`HVER`を一括で送信する。キュー容量は2048件。
- 合格条件:
  - `OK`がちょうど3001個
  - `Buffer full`の表示が0
  - 終了後の`HVER`が`OK`
- 修正前FWでは、キューが満杯になるとCore0が止まり、USB全体が停止した。
  - ホストのWriteFileもcloseできなくなり、python.exeが終了不能になった。
  - 復旧には`flash_reset.ps1`が必要。
- 修正後は、デバイスが受信を保留してホスト側に待ってもらう方式になる。ホストの書込みは時間がかかるが止まらない（`night_lib`の`write_timeout`は30秒）。

## B. 混在負荷（`tools/python/night_mix.py`）

```powershell
python tools\python\night_mix.py 60 6 1000      # 60秒、同時6件、seed=1000
# 合格: seed=1000 sent=... done=... errors=0  RESULT PASS
pwsh -NoProfile -File tools\scripts\run_mix_loop.ps1 -Runs 20 -Seconds 60 -SeedBase 1000 -Log tools\logs\mix.log
# 合格: TOTAL 20/20 PASS
```

- 14種類の操作をseedで決めた乱数で選び、常に6件を流しっぱなしにする。
- ホスト側では、バッファ64KiBの写し（shadow）とROM 32KiBの写しで、すべての応答を照合する。

| 種類 | 内容 | 照合 |
|---|---|---|
| BRCV | ランダムな位置と長さ（最大8KiB） | shadowへ反映 |
| BSND | ランダムな位置と長さ（最大6KiB） | shadowとバイト一致 |
| RMRD | bank b〜b+n-1 | ROMとバイト一致 |
| SMTH | ランダムなオフセット | ハッシュ一致 |
| SMRD / SDMP / BDMP | | 値・ダンプ一致 |
| BCLR | | shadowへ反映 |
| HVER/HINF/HSTS/SCHK | | `OK` |
| SMWR / SMTW | slot2 | `OK` |
| IORD / IOWR / IOTW | FFFF | `OK` |
| BSCR | Read slot1＋PUSH | PUSH先をshadowへ反映 |
| バンク切替 | `SMWR,7000,b,1` | 以降の期待値に反映 |

- 改行は既定でCRLF。`$env:MIX_EOL="mixed"`でCRLFとLFを混ぜる。
- 失敗時は次を出力する。
  - `ERR`行（内容不一致は、最初の不一致位置、件数、何バイトずれているか）
  - 8秒無応答なら`mga_peek.ps1`と`mga_halt.ps1`の結果（診断版FWのとき）
  - 直近12件の送信履歴
- 不一致データは`tools/logs/mix_bad_*.bin`と`mix_exp_*.bin`に保存される。

## C. Issue #15と混在負荷の交互回帰

```powershell
# REV_F（COM19）
pwsh -NoProfile -File tools\scripts\run_night_regress.ps1 -Cycles 10     # 約90分
# REV_B2（COM33）
pwsh -NoProfile -File tools\scripts\run_revb2_regress.ps1 -Port COM33 -Cycles 3   # 約25分
```

- 1サイクル = 束8×60秒×5回 ＋ 混在×60秒×3回。
- 合格: 各サイクルとも`TOTAL 5/5 no stall`と`TOTAL 3/3 PASS`。
- 動いているかは、起動後1〜2分でログに`RUN 1 : RESULT: no stall in 60 s`が出ることで確認する（LEDでは判断できない）。

## D. RMRD 2MiB（`tools/python/night_rmrd2m.py`）

```powershell
python tools\python\night_rmrd2m.py 4
# 合格: 全セッションで st=OK len=2097152 かつ SHA1が同一（SAME）、RESULT PASS
```

- `RMSET,7000,8000,4000`→`RMRD,0,80`（KOEIの128バンク×16KiB）を、open/closeを挟んでN回行う。
- 実測（KOEI）:

| 基板 | 1回あたり |
|---|---|
| REV_F | 約3.88秒 |
| REV_B2 | 約4.07秒 |

- どちらも、SHA1の先頭は`739de3b79f7201f7`だった。
- 先細り（転送速度が次第に落ちる現象）の判定は、各回の時間が大きく増えないことで行う。KOEIでは再現しなかった。大戦略（ASCII16）は未試験。

## E. 実施済み結果（参考）

| FW | 基板 | 束8 | 混在 |
|---|---|---|---|
| 202612160312（修正途中） | REV_F | 10＋30回すべて完走 | 20回PASS |
| 202612160435 | REV_F | 25＋50回すべて完走 | 15＋30回PASS |
| 202612161218 | REV_F | 10回完走 | 6回PASS |
| 202612161614（最終リリース） | REV_F | 10回完走 | 6回PASS |
| 202612161614（最終リリース） | REV_B2 | 15回完走 | 9回PASS |

1回あたりの転送量:

| 基板 | 束8（60秒） |
|---|---|
| REV_F | 約40〜42.7MB |
| REV_B2 | 約28.5〜30.9MB |

速度差の原因は未確定。束8はスロット電源OFFのNOP負荷なので、スロットアクセス方式の違いでは説明できない。
