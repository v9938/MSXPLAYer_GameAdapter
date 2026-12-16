# MSXPLAYer_CR 検証シナリオ集（2026-12-13〜16実施分）

このフォルダは、MSXPLAYer_CR（ILF ROM Cassette Reader V2、RP2350）のFWに対して実施した全試験を、他のAIモデルや担当者が同じ手順・同じ判定基準で再実施できるようにまとめたもの。

## 読む順番

| # | ファイル | 内容 |
|---|---|---|
| 0 | `README.md` | 本書。全体像と実行順 |
| 1 | `01_環境と安全規則.md` | 機材、COMポート、ビルド、書込み・リセット、**禁止事項** |
| 2 | `02_試験ツール一覧.md` | `tools/`配下の各スクリプトの役割・引数・出力 |
| 3 | `10_Issue個別回帰_4-13.md` | GitHub Issue #4〜#13の修正前後試験 |
| 4 | `11_Issue15_USB停止.md` | Issue #15（BRCV+BSCR連続でUSB停止）の再現・診断・合否 |
| 5 | `20_機能境界値試験.md` | `night_func.py`（103項目） |
| 6 | `21_異常系試験.md` | `night_abuse.py`（11項目） |
| 7 | `22_組合せ試験.md` | `night_combo2.py`（16項目）、`night_extra.py`（9項目） |
| 8 | `23_スクリプト試験.md` | `night_script.py`（BSCR/LSCR 18項目） |
| 9 | `24_BRCV中断試験.md` | `night_brcvto.py`（17項目、仕様変更3-10） |
| 10 | `25_レビュー指摘再現試験.md` | `night_review.py`（10項目） |
| 11 | `30_負荷・キュー・RMRD試験.md` | キュー超過、混在負荷、RMRD 2MiB、送受同時 |
| 12 | `40_ビルド・パッチ検証.md` | TinyUSBパッチ適用判定、MGA_DIAG分離、反映用フォルダのクリーンビルド |
| 13 | `50_HSETタイミング実測.md` | ロジアナでのRD/WR/MEM WAIT実測（任意） |
| 14 | `90_合否基準と記録様式.md` | 最終合否の判定表、記録テンプレート、既知の注意点 |

## 最短の再実施手順

1. `01`の前提を満たす。REV_FまたはREV_B2を接続し、COMポートを確認する。
2. `40`のとおりリリース版（`MGA_DIAG=OFF`）をビルドする。
3. `01`の手順で書込み・完全リセットを行い、`HVER`を確認する。
4. `20`〜`25`の単体試験を実行する（合計約15分）。
5. `30`のキュー超過・RMRD試験を実行する（約3分）。
6. `11`と`30`の交互回帰（束8＋混在負荷）を実行する（3サイクルで約25分）。
7. `90`の判定表に結果を記入する。

```powershell
# 例: REV_B2 が COM33 の場合（PowerShell、FIRMWARE フォルダで実行）
$env:MGA_PORT = "COM33"; $env:MGA_REV = "REV_B2"
foreach ($t in "night_func","night_review","night_abuse","night_combo2","night_script","night_extra","night_brcvto") {
  python "tools\python\$t.py"
}
python tools\python\night_qfull.py 3000
python tools\python\night_rmrd2m.py 2
pwsh -NoProfile -File tools\scripts\run_revb2_regress.ps1 -Port COM33 -Cycles 3
```

## 実施済み結果の要約（FW 202612161614 リリース版）

| 試験 | REV_F（COM19） | REV_B2（COM33） |
|---|---|---|
| 機能・境界値 | 103/103 | 103/103 |
| レビュー指摘再現 | 10/10（修正前FWでは2/10） | 10/10 |
| 異常系 / 組合せ / スクリプト / 大容量 / BRCV中断 | 11 / 16 / 18 / 9 / 17 全PASS | 同左 |
| コマンドキュー超過（3000件） | PASS | PASS |
| RMRD 2MiB×2 | SHA1一致、約3.88秒 | SHA1一致、約4.07秒 |
| Issue #15 束8×60秒 | 累計145回完走（夜間〜最終） | 15/15完走 |
| 混在負荷60秒 | 累計80回以上PASS | 9/9 PASS |

開発時の詳細な記録（夜間試験・実機検証・HSET実測）は非公開。必要な手順と判定基準は本フォルダに含めた。

## 重要な前提

- 試験はすべて**実機（ハードウェア）**が必要。シミュレーションでは代用できない。
- 試験スクリプトは、試験内容の**定義そのもの**である。本書の記述とスクリプトが食い違う場合はスクリプトを正とし、本書を修正する。
- 判定は必ず実測値で行う。「たぶん通る」「コード上は正しい」は合格の根拠にしない。
- 修正前後の比較をする場合は、同じ基板・同じカセット・同じ手順で行う。
