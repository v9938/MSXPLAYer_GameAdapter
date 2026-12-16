# 50 HSETタイミング実測（任意、ロジアナ使用）

出典: 開発時のHSET実測記録（2026-12-13、非公開）（REV_F、FW202612140112）。

文書のWAIT表記（CPUサイクル数）を確かめるための試験で、FWの合否判定には必須ではない。

## 採取設定

- 機材: ZEROPLUS LAP-C322000、sigrok-cli 0.7.2
- 割当: B1=/RD、B2=/WR、B7=/SLTSEL
- 必ず`voltage_threshold=1.5-1.5`を指定する（指定しないと定値しか取れない）。

```powershell
sigrok-cli.exe -d zeroplus-logic-cube --config samplerate=200m:voltage_threshold=1.5-1.5:captureratio=20 `
  --samples 2000000 --triggers B1=0 -O binary -o hset_<条件>.bin
```

- 5ns/サンプル、little-endian uint32。立下りと立上りが両方観測できたパルスだけを数える。

## 条件

| 対象 | 固定する設定 | 発生させる操作 |
|---|---|---|
| RDWAIT | MEMWAIT=0、WRWAIT=18 | `SMTR,4000,1000,0,1`の繰り返し |
| MEMWAIT | RDWAIT=100、WRWAIT=18 | 同上（連続ReadのHigh間隔を測る） |
| WRWAIT | MEMWAIT=0、RDWAIT=100 | `SMWR,6000,00,1`の繰り返し（KOEIのbank0選択。これ以外へは書かない） |

HSETの値は16進で指定する（10進の18/50/100/150/200は`12/32/64/96/C8`）。

## 実測結果（RDWAIT /RD Low幅、ns）

| RDWAIT（10進） | 中央値 | 平均 |
|---:|---:|---:|
| 18 | 200 | 204.0 |
| 50 | 405 | 407.5 |
| 100 | 755 | 761.8 |
| 150 | 1110 | 1113.8 |
| 200 | 1445 | 1443.1 |

- 傾き: RDは約6.87ns/値、WRは約6.85ns/値、MEMの間隔は約7.11ns/値。
- 基底幅: RDは約75ns、WRは約67ns。
- 150MHzのCPUサイクル（6.67ns）にGPIO操作などの処理時間が加わったものと解釈した。

## 判定

- `com_command.md`のHSETの補足（CPUサイクル数、約6.9ns/値、基底約75/67ns）と矛盾しないこと。
- 測定後は`HSET,0,0`、`HSET,1,64`、`HSET,2,12`で既定値に戻し、`HINF`で`MEMWAIT,0`、`RDWAIT,100`、`WRWAIT,18`を確認する。
