# 24 BRCV本体受信の中断試験（`tools/python/night_brcvto.py`、17項目）

仕様変更（夜間試験3-10、FW v2.11以降）の検証。仕様は`com_command.md`のBRCV備考とHSETの表を参照。

```powershell
python tools\python\night_brcvto.py
# 合格: SUMMARY 17/17 passed
```

## 仕様（要点）

| きっかけ | 動作 |
|---|---|
| DTR OFF（ポートclose）、BREAK、USB切断 | 受信途中の状態と未処理の受信データを捨てる。応答なし。再接続後すぐにコマンドを受け付ける。送信キューは捨てない |
| 最後の受信から`HSET,4`の時間（既定1000ms）途切れた | `FAIL`を返す。その後、同じ時間データが途切れるまで受信を捨てる（遅れて届いた残りをコマンドとして実行しない） |
| `HSET,4,0` | 無効（従来どおり待ち続ける） |
| `HSET,4,<v>`（v > FFFF） | `FAIL` |
| `HINF` | `BRCVTO,<ms 10進>` |

## 項目

| # | 項目 | 操作 | 期待値 |
|---|---|---|---|
| 1 | HINF BRCVTO default 1000 | `HINF` | `BRCVTO,1000` |
| 2 | gap 500ms < 1000ms completes | `BRCV,0,200`の本体を100h送り、0.5秒待ってから残りを送る | `OK`、データ一致 |
| 3 | gap > 1000ms -> FAIL | 本体80hだけ送って待つ | 0.9〜2.5秒後に`FAIL` |
| 4 | HVER after timeout | 1.2秒待ってから`HVER` | `OK` |
| 5 | late data discarded | タイムアウト直後の捨てている間に`HVER`と`BCLR,0,10,AA`を送る | どちらも実行されない（応答なし、0〜Fは変化なし） |
| 6 | HSET,4,0 accepted | `HSET,4,0`→`HINF` | `BRCVTO,0` |
| 7 | BRCVTO=0: no timeout | 本体80hで2.5秒待つ | 応答なし（TIMEOUT） |
| 8 | BRCVTO=0: padding completes | LFを80h送って本体を埋める | `OK` |
| 9 | HSET,4,10000 -> FAIL | | `FAIL` |
| 10 | BRCVTO=200ms | `HSET,4,C8` | 1秒以内に`FAIL` |
| 11 | HSET,4 default restore | `HSET,4` | `BRCVTO,1000` |
| 12 | close mid BRCV -> HVER immediately | 本体途中でclose→再open | 0.5秒以内に`HVER`が`OK` |
| 13 | BSND after reconnect | | 16B＋`OK` |
| 14 | BREAK mid BRCV -> HVER | 本体途中でBREAK | `HVER`が`OK` |
| 15 | no-DTR host: recovered by timeout | DTR/RTSをOFFのまま本体途中でclose→open→1.6秒待つ | `HVER`が応答する |
| 16 | 64KB BRCV with timeout enabled | 64KiBの本体を途切れなく送る | `OK`、一致（誤タイムアウトなし） |
| 17 | ERROFF: timeout counted as FAIL | ERROFF中にタイムアウト→`ERRON` | `FAIL`、`FAIL : 1` |

## 再現時の注意

- タイムアウトの`FAIL`が出た直後にホストが開き直すと、新しい接続で古い`FAIL`を受け取ることがある。試験側は開いた直後に受信バッファを捨てる（`Dev()`が`reset_input_buffer()`する）。
