# 11 Issue #15 BRCV＋BSCR連続送信でUSB通信が停止

## 1. 症状

- ホストが`BRCV`（スクリプト本体の送信）と`BSCR`（実行）を8組ずつパイプラインで送り続けると、数秒〜数十秒でデバイスがUSB OUTを受け付けなくなる。
- ホスト側では`WriteFile`がerror 121（セマフォタイムアウト）で失敗する。

## 2. 再現ツール

`tools\host\bin\mga_stall_repro.exe <COM> 8 <秒> [--hold-stall]`

- 原文のSHA256は`BE99E4F5EDC51EB9DE906E6E3FCC73C8584AD60D3415C33F078362C1279ECEA3`。
- スロット電源OFFで、NOPのスクリプトを最大8組流し続ける。
- 合格: `RESULT: no stall in 60 s (<束数> packets, <bytes> bytes)`
- 不合格: `RESULT: STALL ...`、または`WriteFile error 121`

```powershell
$env:MGA_PORT = "COM19"
pwsh -NoProfile -File tools\scripts\run_repro10.ps1 -Port COM19 -Runs 10 -Seconds 60 -Log tools\logs\repro.log
# 出力最後: TOTAL 10/10 no stall
```

## 3. 判定基準

| 判定 | 条件 |
|---|---|
| 合格 | 60秒×10回以上の連続で、すべて`no stall` |
| 参考値（REV_F） | 1回あたり約38,000〜40,600束、約40〜42.7MB |
| 参考値（REV_B2） | 1回あたり約27,000〜29,400束、約28.5〜30.9MB |
| 試験無効（不合格に数えない） | 開始前の`HVER`が無応答（Core1未起動）、COMが開けない、別プロセスがポートを使用中 |

修正前FW（bb58f7b系）は10回中10回停止した（停止開始は14.8〜41秒）。

## 4. 真因（実測で確定した事実）

| 調査 | 結果 |
|---|---|
| TinyUSBのイベントキュー溢れ | 溢れカウンタは常に0。**原因ではない** |
| ホスト側（UCX ETW） | 最終OUT URBは投入済みで5秒後にCANCELLEDとなっていた。「ホストがURBを出していない」は否定 |
| 停止中のCore0（診断版、非halt読取り） | `cdc_task()`の`cdc_output_mutex`取得の直前で約32秒止まっていた |
| 原因1 | Core1の`cdc_queue_reserve()`が、送信キュー満杯の間mutexの取得と解放を休みなく繰り返していた。このためCore0がmutexを取れず（飢餓）、USB処理が止まっていた |
| 原因2 | SDKの`mutex_enter_blocking()`は、RP2350の回避策（`PICO_SYNC_RP2350_SPIN_LOCK_WORKAROUND`）でWFEを2回実行する。解放側のSEVは1回なので、mutexが空いていても待つ側が眠り続ける。停止時のCore0のPCは`0x20000de4`（2回目のwfeの直後）で、mutexは未所有（owner=0xff）だった |

## 5. 修正（main.c）

- `cdc_queue_reserve()`: 送信キューが満杯の間は、mutexを持たずに`cdc_tx.count`を監視して10µs待つ。
- `cdc_task()`: 冒頭のmutex取得を`mutex_try_enter()`にする（取れなければUSB処理へ戻る）。
- アプリ内の`mutex_enter_blocking()`9箇所を、`mutex_enter_spin()`（`mutex_try_enter`の繰り返し、WFEなし）に置き換える。

ソースでは`Issue #15:`というコメントで検索できる。

## 6. 停止を再現したときの診断手順（診断版FWが必要）

1. `cmake -S . -B build-diag -G Ninja -DMGA_DIAG=ON`でビルドして書き込む。
2. `pwsh -NoProfile -File tools\diag\run_repro_catch.ps1 -Runs 20 -Seconds 60`を実行する。
   - 停止を検出すると、ハンドルを保持したまま非haltで次を採取する。
     - `mga_core0_stage`／`mga_core1_stage`（各コアの処理位置）
     - `mga_usb_loops`（増えていればCore0は回っている）
     - `count`（コマンドキュー件数）
     - `mga_out_event_enter`／`dequeued`
     - EP2 OUTのBUFCTRL（`0x50100094`）
   - ログは`tools/logs/repro_catch.log`に出る。
3. mutexの状態は`tools\diag\mga_peek.ps1`で読む（`out_mutex=`／`prod_mutex=`／`cmd_mutex=`）。
4. PCを見る場合は`tools\diag\mga_halt.ps1`を使う（両コアを短時間haltして再開する）。

**注意**: GDBでのhaltや単一ステップは、タイミングを変えて症状を消すことがある。非haltでの読み取りを優先する。

## 7. 関連して見つかった不具合

| 番号 | 不具合 | 確認する試験 |
|---|---|---|
| 夜間試験3-4 | コマンドキューが満杯になると、`Buffer full`の表示の中でCore0が自分を待って止まる | `night_qfull.py` |

これもUSB全体の停止として現れ、Issue #15と見分けにくいため、合わせて確認する。
