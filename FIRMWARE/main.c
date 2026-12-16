////////////////////////////////////////////////////////////////////////
//
// MSXPLAYer Gaming Cartridge Reader/Writer
// Copyright 2025 @V9938
//	
//	25/10/20 V0.5		1st version (for Test)
//	25/11/05 V0.6		暫定Release版
//                      PCB Version B対応 (1Slot,2Slot版)
//                      コマンドリストを commands.c/h に分割
//                      ポートリストを ports.c/h に分割
//                      stdarg.h を追加 (cdc_printf の可変引数対応)
//                      z80AddressVaild / bufAddressVaild の不適切な戻り値を修正
//                      tud_cdc_rx_cb 内の skipByte の扱い修正
// (以降公開版)
//  26/04/06 V1.0       正式Release版(1SLOT版) 
//                      Single Slot版 PCB Rev C/D対応
//                      SLOT IFの電圧を3.3V>5Vに変更
//                      CLOCK端子の対応
//                      量産テスト向け機能の追加
//                      Scriptモードの追加など
//  26/04/13 V1.1       DTR信号監視の修正 
//                      受信キャラクタLFCR判定を接続毎にリセットするように変更
//                      CDCのENDPOINTのバッファーサイズを1024>64に変更
//  26/04/14 V1.11      POWER OFF時の電源安定待ち時間を1ms>100msに変更
//  26/04/18 V1.12      LSCRを追加、スクリプトのLoop回数を外部から設定可能にした。（出荷FW)
//  26/05/20 V1.20      SMTHコマンドの追加、スクリプトのPUSH命令を追加
//  26/05/20 V1.21      MSX初期のROMカセットではアクセス速度が<180ns以上ものが散見されたので
//                      読み込みタイミングを調整した
//  26/05/28 v1.30      BS6101を採用したASCII3 ROMの動作不良対策で書き込み時のRD信号をPushPullに変更
//  26/05/31 v1.40      HVERの表示変更、Megarom Read支援コマンドRMSET/RMRDを追加
//  26/06/01 v1.41      IOTRのIOアドレス加算の仕様を変更
//  26/06/01 v1.42      RMRDのBANK指定のバグを修正
//  26/06/01 v1.43      CDC OUTPUT BUFFERのmutex制御を追加
//  26/09/07 v2.00      PCB REV_B2/REV_F判別、REV_Fデータバスバッファ制御を追加
//                      REV_F用Factory GPIO Testを追加
//                      Pico SDK 2.3.0、TinyUSB 0.21.0、RP2354B独自ボード定義へ更新
//                      PCB REV_F判定をGPIO6出力とGPIO5入力の比較方式へ変更
//  26/09/27 v2.10      USB CDC大量転送時の送受信安定性を改善
//                      CDC送信キューと送信中状態を一元管理し、Core間排他制御を修正
//                      ホスト受信遅延時のTX FIFO上書きを禁止し、バックプレッシャー制御を追加
//                      USB切断時の送信キュー破棄とDTR/RTS変更時のキュー維持に対応
//                      TinyUSB 0.21.0へUSBDイベントキュー飽和時の復旧パッチを追加
//                      BRCVのLF、CR、CRLF、LFCR終端処理を修正
//                      時間依存のメモリ・IOアクセス関数をRAM実行へ変更
//  26/12/16 v2.11      Issue #15: CDC送信キュー満杯時のmutex連続取得によるCore0のUSB処理停止を修正
//                      mutex待ちをWFE無しのtry_enter方式へ変更(RP2350回避策の二重WFEでの取りこぼし対策)
//                      16進引数を飽和変換し、80000000h以上の値が負値となりバッファ外を書換える問題を修正
//                      空パラメータの位置保持(strsep化)と第5パラメータ(Slot/Mode)の解析漏れを修正
//                      コマンドキュー満杯時は受信を保留してUSBバックプレッシャーをかける(取りこぼし/停止防止)
//                      BRCVはバッファ使用コマンドの完了を待ってから受信し、実行順序を保証
//                      BRCV長さ0の即時完了、行長超過時は次の改行まで破棄、改行コードの学習に対応
//                      LSCR,0指定時にBSCRの条件ループが無限ループになる問題を修正
//                      BRCV本体受信中のDTR OFF/BREAK/USB切断で受信を中断し、再接続後すぐコマンド受付へ復帰
//                      BRCV本体の途切れタイムアウト(HSET,4 既定1000ms、0で無効)でFAILを返し中断、HINFにBRCVTO表示
//                      ローカルレビュー指摘対応: 空行での改行誤学習、初回BRCVのCR/LF分割、LSCR,0の成立時FAIL、
//                      BRCV待ちのキュー走査をO(1)化、タイムアウト判定の早期return、診断コードをMGA_DIAG(既定OFF)へ分離、
//                      TinyUSBパッチ適用済み判定の誤判定(クリーンビルドで未適用)を修正
//  (注) 修正箇所のコメント "夜間試験3-n" は patch#15/夜間試験_20261216.md の不具合番号(GitHub Issue未起票)
//       "レビュー#n" は同書13章のローカルレビュー指摘番号
//
////////////////////////////////////////////////////////////////////////

/*
 * Copyright (c) 2024 Raspberry Pi (Trading) Ltd.
 * SPDX-License-Identifier: BSD-3-Clause
 *
 * 修正点:
 *  - コマンドリストを commands.c/h に分割
 *  - ポートリストを ports.c/h に分割
 *  - parse_hex_string 等の挙動は保持
 *  - stdarg.h を追加 (cdc_printf の可変引数対応)
 *  - z80AddressVaild / bufAddressVaild の不適切な戻り値を修正 (bool を返す)
 *  - tud_cdc_rx_cb 内の skipByte の扱い修正（スキップ時に書き込みを行わない）
 *
 */

#include <stdio.h>                              // printf 用 // 標準入出力
#include <stdlib.h>                             // 標準ライブラリ
#include <bsp/board_api.h>                      // ボード API // TinyUSB/board 初期化
#include <tusb.h>                               // TinyUSB core

#include <string.h>                             // 文字列操作 // strcpy/strtok 等
#include <stdbool.h>                            // bool 型
#include <ctype.h>                              // toupper() 等
#include <stdarg.h>                             // va_list 等 (cdc_printf 用) // 追加

#include "hardware/pwm.h"
#include "hardware/gpio.h"                      // GPIO API // RP2040
#include "hardware/timer.h"                     // タイミング API
#include "hardware/structs/io_bank0.h"
#include "pico/multicore.h"                     // マルチコア API // core1 起動
#include "pico/stdio.h"                         // stdio 初期化
#include "pico/mutex.h"                         // mutex
#include "hardware/clocks.h" // set_sys_clock_khz  // クロック API
#include "ws2812.pio.h"                         // WS2812 PIO プログラム
#include "hardware/structs/systick.h"           // systick 直接操作 (shortpause マクロ)
#include "pico/bootrom.h"                       // reset_usb_boot 等
#include "boot/picoboot.h"
#include "boot/picobin.h"
#include "pwm_low_hiz.pio.h"                    // コンパイル済みPIOプログラムヘッダ
#include "pwm_push_pull.pio.h"                  // REV_F用Push-Pullクロック
#include "pico/version.h"                       // SDKのバージョン情報
#include "build_timestamp.h"                    // TimeStampのヘッダーファイル

#include "commands.h"                           // 別ファイルに分割したコマンドテーブル // commands.c 参照
#include "ports.h"                              // 別ファイルに分割したボードピン定義 // ports.c 参照
#include "slot_bus.h"                           // PCBリビジョン別スロットバス処理
#include "factory_test.h"                        // PCBリビジョン別出荷GPIOテスト

//#define HW_NAME     "ILF ROM Cassette Reader V2" // ハード名
#define HW_NAME     "ILF ROM Cassette Reader V2" // ハード名

// Hardware Infomation
#define HWINFO_SLOTNUM          1           // スロット数
#define HWINFO_POWERCTRL        1           // SLOT Power Control          (0無/1有)
#define HWINFO_SLOTPHY          2           // SLOTの物理配置情報　bit0 Slot0 / bit1 Slot1 / bit2 Slot2 /bit3 Slot3     
//#define HWINFO_CURRENTSENSOR    1           // 電流センサ                   (0無/1有)
#define HWINFO_PWR12V           0           // 12V/-12V DCDC Unit          (0無/1有)
#define HWINFO_SLOTCLOCK        0           // スロットのクロック供給        (0無/1有)
#define HWINFO_LINEOUT          0           // スロットのLineOut            (0無/1有)
#define HWINFO_PSGUNIT          0           // PSGUNIT                     (0無/1有)

//#define PCBVER_B
#define PCBVER_B2_F

#ifdef PCBVER_B2_F
//Rev B2/F
    #define HW_VERSION  (pcbRevValid ? (pcbRevF ? "REV_F" : "REV_B2") : "UNKNOWN") // ハードリビジョン
    #define HWINFO_CURRENTSENSOR    1           // 電流センサ                   (0無/1有)
    #define SlotPowerON()            gpio_put(2, 0)
    #define SlotPowerOFF()           gpio_put(2, 1)
#endif

#ifdef PCBVER_B 
//Rev B
    #define HW_VERSION  "REV_B"                      // ハードリビジョン
    #define HWINFO_CURRENTSENSOR    0           // 電流センサ                   (0無/1有)
    #define SlotPowerON()            gpio_put(2, 1)
    #define SlotPowerOFF()           gpio_put(2, 0)
#endif


#define IS_RGBW true
#define NUM_PIXELS 1
#define CLOCK_PIN 7

#ifdef PICO_DEFAULT_WS2812_PIN
#define WS2812_PIN PICO_DEFAULT_WS2812_PIN      // デフォルトの WS2812 ピン
#else
    #ifdef PCBVER_B 
    //Rev B
        #define WS2812_PIN 6                            // デフォルト GP6 を使用 // 元の定義に合わせる
    #endif
    #ifdef PCBVER_B2_F
    // Rev B2-
        #define WS2812_PIN 4                            // デフォルト GP4 を使用 // 元の定義に合わせる
    #endif
#endif

#define BIN_DEBUG 1
// #define MAX_STRING   32                          // (注) commands.h と整合
#define MAX_ARG      4
#define RX_BUF_SIZE  2048
#define ASCII_LF     0x0A
#define ASCII_CR     0x0D
#define HEX_ARG_LIMIT 0x1000000                  // 夜間試験3-2: 16進引数の上限(飽和値)。全範囲チェックで範囲外となる
#define CMD_BUF_NUM  2048
#define DATABUF_SIZE 64*1024                     // 64KB バッファ
#define CMP_LOOP     1000
uint32_t cmpLoopMax = CMP_LOOP;                  // Issue #9: LSCRの上限を16bitへ切り捨てない


#define LED_PIN      25
#define shortpause(a){systick_hw->cvr=0;while(systick_hw->cvr>a){};} // systick を使った短待ち

//HSET定義
#define HSET_ADDRESS_MEMWAIT 0
#define HSET_DEFNUM_MEMWAIT 0                     // MEMWAIT初期値(0ns)

#define HSET_ADDRESS_RDWAIT 1                     
#define HSET_DEFNUM_RDWAIT 100                   // MEM Read時のRD信号幅 初期値(1000ns)

#define HSET_ADDRESS_WRWAIT 2
#define HSET_DEFNUM_WRWAIT 18                    // MEM Read時のWr信号幅 初期値(180ns)

#define HSET_ADDRESS_P6MODE 3
#define HSET_DEFNUM_P6MODE false                // PC6001 modeの 初期値(無効)

#define HSET_ADDRESS_BRCVTO 4
#define HSET_DEFNUM_BRCVTO 1000                 // BRCV本体の受信途切れタイムアウト初期値(ms)。0で無効
#define HSET_MAX_BRCVTO 0xFFFF                  // BRCVタイムアウト設定の上限(ms)


uint8_t slotMem[DATABUF_SIZE];                    // ワークバッファ (64KB) // スロットデータ保存領域
uint8_t defaultSlot = 1;                          // デフォルトスロット番号 // SSEL 未指定時使用
bool displayFlag = true;                          // 結果出力フラグ // true: OK/FAIL を表示
uint32_t passCount = 0;                           // 表示OFF時の成功カウント(スクリプトモードのモードでも使います)
uint32_t errCount = 0;                            // 表示OFF時の失敗カウント(スクリプトモードのモードでも使います)
int lastError = 0;                                // 最後のエラーコード
bool sltPower = false;                            // スロット電源状態フラグ // true = ON
bool sltAcc = false;                              // スロットアクセス中フラグ // true = アクセス中
bool crlfFlag = false;                            // CR/LF 判定フラグ (BRCV 用)
bool comdbgFlag = false;                          // CMD実行LOGフラグ
int wrWait = HSET_DEFNUM_WRWAIT;                  // Memory Write時のwr信号Low時間(n x 10ns)
int rdWait = HSET_DEFNUM_RDWAIT;                  // Memory Read時のrd信号Low時間(n x 10ns)
int memWait = HSET_DEFNUM_MEMWAIT;                // Memory R/W時のアクセスのWait時間(n x 10ns)
bool p6_16kbMode = false;                         // PC6001 mode
bool pcbRevF = false;                             // PCB REV_F判定フラグ
bool pcbRevValid = true;                          // PCBリビジョン判定結果
static const slot_bus_ops_t *slot_bus_ops = &slot_bus_b2_ops;

void init_all_pins(void);

void slot_bus_select(bool rev_f) {
    slot_bus_ops = rev_f ? &slot_bus_rev_f_ops : &slot_bus_b2_ops;
}

void slot_bus_data_input(void) {
    slot_bus_ops->data_input();
}

void slot_bus_init_pins(uint64_t out_mask) {
    slot_bus_ops->init_pins(out_mask);
}

void slot_bus_control_write(uint64_t mask, uint64_t value) {
    slot_bus_ops->control_write(mask, value);
}

int __not_in_flash_func(slotM1ReadData)(uint8_t slot, uint16_t address, uint8_t *data) {
    return slot_bus_ops->m1_read(slot, address, data);
}

int __not_in_flash_func(slotReadData)(uint8_t slot, uint16_t address, uint8_t *data) {
    return slot_bus_ops->mem_read(slot, address, data);
}

int __not_in_flash_func(slotWriteData)(uint8_t slot, uint16_t address, uint8_t data) {
    return slot_bus_ops->mem_write(slot, address, data);
}

int __not_in_flash_func(slotReadIO)(uint16_t address, uint8_t *data) {
    return slot_bus_ops->io_read(address, data);
}

int __not_in_flash_func(slotWriteIO)(uint16_t address, uint8_t data) {
    return slot_bus_ops->io_write(address, data);
}

uint slice_num;

PIO pio = pio0;                                  // PIO0 を使用
// ===== ステートマシン 0: WS2812 制御 (GPIO4) =====
uint sm_ws2812 = 0;
// ===== ステートマシン 1: CLK3.58MHz (GPIO7) =====
uint sm_slotclk = 1;

#define LED_STATUS_IDLE  0
#define LED_STATUS_READY 1
#define LED_STATUS_PON   2
#define LED_STATUS_ACC   3
bool ledChgReq  = false;
uint8_t ledColorR[4];
uint8_t ledColorG[4];
uint8_t ledColorB[4];

typedef enum {
    FACTORY_LED_NONE,
    FACTORY_LED_PASS,
    FACTORY_LED_FAIL
} factory_led_result_t;

volatile factory_led_result_t factoryLedResult = FACTORY_LED_NONE;

// スクリプトモードのエラーコード定義
typedef enum {
    SUCCESS = 0,
    ERR_INVALID_COMMAND = -1,
    ERR_FUNCTION_FAILED = -2,
    ERR_INVALID_SLOT = -3,
    ERR_OUT_OF_BOUNDS = -4,
    ERR_LOOP_OUT = -5
} ErrorCode;

// スクリプト実行エンジン状態を保存する構造体
typedef struct {
    uint8_t lastData;      // 直近の命令で使用したdata
    uint16_t instructionPC; // 現在の命令ポインタ
    uint32_t waitEndTime;   // Wait終了時刻（マイクロ秒）
    uint8_t isWaiting;      // Wait状態フラグ
} ExecutionState;

ExecutionState execState = {0, 0, 0, 0};

// GPIO組み合わせテーブル（実装はfactory_test_*.cへ分離）
#if 0
typedef struct {
    uint gpio_out;
    uint gpio_check;
} GPIO_PAIR;

const GPIO_PAIR gpio_pairs[] = {
    {7, 9},      // GPIO7-9
    {8, 10},     // GPIO8-10
    {11, 13},    // GPIO11-13
    {12, 14},    // GPIO12-14
    {15, 17},    // GPIO15-17
    {16, 18},    // GPIO16-18
    {19, 21},    // GPIO19-21
    {20, 22},    // GPIO20-22
    {23, 25},    // GPIO23-25
    {24, 26},    // GPIO24-26
    {27, 32},    // GPIO27-32
    {31, 33},    // GPIO31-33
    {34, 36},    // GPIO34-36
    {35, 37},    // GPIO35-37
    {38, 40},    // GPIO38-40
    {39, 41},    // GPIO39-41
    {42, 45},    // GPIO42-45
    {43, 46},    // GPIO43-46
    {44, 47}     // GPIO44-47
};

const int NUM_GPIO_PAIRS = sizeof(gpio_pairs) / sizeof(GPIO_PAIR);

// REV_F GPIO組み合わせテーブル（RP2350B QFN端子で隣接しないGPIOを組み合わせる）
const GPIO_PAIR gpio_pairs_rev_f[] = {
    {7, 31},     // 出力専用GPIO
    {24, 32},
    {25, 33},
    {26, 34},
    {27, 35},
    {37, 8},
    {38, 9},
    {18, 21},    // 通常GPIO
    {19, 22},
    {20, 36},
    {23, 39}
};

// REV_F BUFDIRチェック用テーブル（gpio_outはバッファ側GPIO）
const GPIO_PAIR gpio_pairs_rev_f_buf[] = {
    {40, 10},
    {41, 11},
    {42, 12},
    {43, 13},
    {44, 14},
    {45, 15},
    {46, 16},
    {47, 17}
};

const int NUM_GPIO_PAIRS_REV_F = sizeof(gpio_pairs_rev_f) / sizeof(GPIO_PAIR);
const int NUM_GPIO_PAIRS_REV_F_BUF = sizeof(gpio_pairs_rev_f_buf) / sizeof(GPIO_PAIR);
#endif

// MEGAROM Mapperの設定値
typedef struct {
    bool megarom;            // 非MegaROM or MegaROM 
    uint16_t mapSelAddress;  // MEGAROM Mapperの選択アドレス 
    uint16_t romReadAddress; // Mapper Read Address
    uint16_t romReadSize;    // Mapper Read size
} MegaROM_Mapper;

MegaROM_Mapper romMapper ;



// MUTEX
auto_init_mutex(cmdcount_mutex);
auto_init_mutex(cdc_output_mutex);
auto_init_mutex(cdc_producer_mutex);


// PIO にデータを流すラッパー
static inline void put_pixel(uint32_t pixel_grb) {
    pio_sm_put_blocking(pio0, sm_ws2812, pixel_grb << 8u); // PIO0 SM0 にデータをブロッキングで送信 // WS2812 用データ送信
}

// gpioc_hi のマスク書き換えヘルパ
static inline void gpiohi_put_masked(uint32_t mask, uint32_t value) {
    gpioc_hi_out_xor((gpioc_hi_out_get() ^ value) & mask); // 現在値と XOR → マスク適用で出力変更
    gpioc_hi_oe_xor((gpioc_hi_oe_get() ^ (~value)) & mask); // 現在値と XOR → マスク適用で出力変更
}

static inline void gpiolo_put_masked(uint32_t mask, uint32_t value) {
    gpioc_lo_out_xor((gpioc_lo_out_get() ^ value) & mask); // 現在値と XOR → マスク適用で出力変更
    gpioc_lo_oe_xor((gpioc_lo_oe_get() ^ (~value)) & mask); // 現在値と XOR → マスク適用で出力変更
}

// GRB を 32bit に合成するユーティリティ
static inline uint32_t urgb_u32(uint8_t r, uint8_t g, uint8_t b) {
    return  ((uint32_t) (r) << 16)  | ((uint32_t) (g) << 8) | (uint32_t) (b); // GRB 順にビットシフト
}

//void custom_cdc_task(void);
void cdc_task(void); // 前方宣言
static void brcv_timeout_task(void); // 夜間試験3-10: 前方宣言


// コマンドリングバッファは commands.h の Command_t を使用 // 実体はここにある
volatile Command_t commandBufs[CMD_BUF_NUM]; // コマンドキュー配列 // Core0 が書き込み Core1 が読む
volatile int write_idx = 0;                  // 次に書き込むインデックス // produce index
volatile int read_idx = 0;                   // 次に読むインデックス // consume index
volatile int count = 0;                      // キュー内の有効エントリ数 // 同期注意
// 夜間試験3-5/レビュー#4: キュー内(実行中を含む)のBuffer使用コマンド数。cmdcount_mutexで更新
static volatile int bufCmdPending = 0;
static bool cmdUsesBuf[CMD_BUF_NUM];         // 各エントリがBuffer使用コマンドか (登録時に設定、完了時に参照)

// RX/TX バッファ
//uint8_t rx_buf[CFG_TUD_CDC_RX_BUFSIZE];      // TinyUSB CDC の RX バッファ // 受信一時格納
//uint8_t tx_buf[CFG_TUD_CDC_TX_BUFSIZE];      // TinyUSB CDC の TX バッファ // 使用箇所あり
static uint8_t rx_buf[CFG_TUD_CDC_RX_BUFSIZE] __attribute__((aligned(4)));
static uint32_t rxLen = 0;                   // 夜間試験3-4: rx_buf の有効長
static uint32_t rxPos = 0;                   // 夜間試験3-4: rx_buf の未処理位置 (コマンドキュー満杯時に保留)
static uint8_t tx_buf[CFG_TUD_CDC_TX_BUFSIZE] __attribute__((aligned(4)));
// RX tmp DATA BUFFER [UART>Reader](64K)
// uint8_t temp_rx_data[DATABUF_SIZE];          // 一時データバッファ（未使用箇所がある） // 将来用
// Line Buffer
#define LINE_BUF_SIZE 2048
char lineBuf[LINE_BUF_SIZE];                 // 1 行のコマンドを蓄えるバッファ // 改行まで保持
size_t lineLen = 0;                          // 現在の lineBuf 長 // インデックス
static bool lineOverflow = false;            // 夜間試験3-8: 行長超過中 (次の改行まで破棄)
// 夜間試験3-7: 改行コード学習 (1文字改行ホストでBRCV本体先頭の改行文字を捨てない)
static bool eolKnown = false;                // 改行コード(1文字/2文字)を直前の行から学習済み
static bool eolAfterLine = false;            // 直前の受信文字が行末の1文字目
static bool eolTwo = false;                  // 学習した改行が2文字(CRLF/LFCR)
static uint8_t eolFirst = 0;                 // 学習した改行の1文字目
static uint8_t eolLast = 0;                  // 直近の行末1文字目

// BRCV本体の受信状態 (切断・途切れ時に中断できるようtud_cdc_rx_cbの外に置く。Core0のみが操作)
static int brcvAddress;                      // BRCV 受信先アドレス(次に書くバッファ位置)
static int brcvRemain;                       // BRCV 本体の残りバイト数
static bool brcvActive = false;              // BRCV 本体受信中
static char brcvPendingEol = 0;              // BRCV直後に残る2文字目の改行コード
static uint32_t brcvLastRxUs = 0;            // BRCV 本体を最後に受信した時刻(us)
static bool brcvDiscard = false;             // 途切れタイムアウト後、無通信になるまで受信を破棄中
static uint32_t brcvTimeoutMs = HSET_DEFNUM_BRCVTO; // HSET,4 で設定する途切れタイムアウト(ms)

// 結果戻り値定義 (元のまま)
#define CMD_OK      0
#define CMD_NULL 1
#define CMD_FAIL    -1
#define CMD_BADPARM -2
#define CMD_UNKNOW  -3

// GPIO ピン定義は ports.c に移動 // board_pins を使用する際 ports.h を include
// bool overCurrent フラグ
bool overCurrent = false;                    // 過電流検出フラグ // 割り込みで立てられる

#define CDC_PRINTF_BUF_SIZE 1024
#define CDC_PRINTF_QSIZE    16

typedef struct {
    char buf[CDC_PRINTF_BUF_SIZE];            // 出力データバッファ // テキスト/バイナリを格納
    uint8_t state;                            // FREE/WRITING/READY/SENDING
    size_t binLength;                         // バイナリ長 (0 => テキスト) // 0 のときは strlen 使用
} cdc_msg_t;

enum {
    CDC_MSG_FREE,
    CDC_MSG_WRITING,
    CDC_MSG_READY,
    CDC_MSG_SENDING
};

typedef struct {
    cdc_msg_t queue[CDC_PRINTF_QSIZE];
    int write_index;
    int read_index;
    int count;
    bool active;
    size_t length;
    size_t offset;
} cdc_tx_state_t;

static cdc_tx_state_t cdc_tx;
#if defined(MGA_DIAG) && MGA_DIAG
// Issue #15診断: RAMだけに進行位置を記録する(USB出力・メモリ確保なし)。CMakeの MGA_DIAG=ON 時のみ有効
volatile uint32_t mga_core0_stage;
volatile uint32_t mga_core1_stage;
volatile uint32_t mga_usb_loops;
volatile uint32_t mga_rx_callbacks;
volatile uint32_t mga_assert_count;
volatile uintptr_t mga_assert_caller;
#define MGA_MARK(stmt) do { stmt; } while (0)
// Issue #15診断: TinyUSBアサートでCPUを止めず、呼出し元をRAMへ記録する
void mga_tusb_assert(void) {
    mga_assert_count++;
    mga_assert_caller = (uintptr_t)__builtin_return_address(0);
}
#else
#define MGA_MARK(stmt) do { } while (0)              // リリースビルドでは診断マーカーを生成しない
#endif

// Issue #15: mutex_enter_blockingはRP2350の回避策で二重WFEとなり、SEVが1回しか来ないと解放済みでも眠り続ける。
// コア間の短時間ロックはWFEを使わずtry_enterで回す
static inline void mutex_enter_spin(mutex_t *m) {
    while (!mutex_try_enter(m, NULL)) tight_loop_contents();
}

static int cdc_queue_reserve(void) {
    while (true) {
        mutex_enter_spin(&cdc_producer_mutex);
        mutex_enter_spin(&cdc_output_mutex);
        if (cdc_tx.count < CDC_PRINTF_QSIZE - 1) {
            int index = cdc_tx.write_index;
            cdc_tx.queue[index].state = CDC_MSG_WRITING;
            cdc_tx.write_index = (cdc_tx.write_index + 1) % CDC_PRINTF_QSIZE;
            cdc_tx.count++;
            mutex_exit(&cdc_output_mutex);
            return index;
        }
        mutex_exit(&cdc_output_mutex);
        mutex_exit(&cdc_producer_mutex);
        // Issue #15: 満杯時はmutexを持たずに空きを待つ（Core0のmutex取得を飢餓させない）
        while (*(volatile int *)&cdc_tx.count >= CDC_PRINTF_QSIZE - 1) {
            busy_wait_us_32(10);
        }
    }
}

static inline void cdc_queue_publish(int index, size_t length) {
    mutex_enter_spin(&cdc_output_mutex);
    if (cdc_tx.queue[index].state != CDC_MSG_WRITING) {
        mutex_exit(&cdc_output_mutex);
        mutex_exit(&cdc_producer_mutex);
        return;
    }
    cdc_tx.queue[index].binLength = length;
    cdc_tx.queue[index].state = CDC_MSG_READY;
    mutex_exit(&cdc_output_mutex);
    mutex_exit(&cdc_producer_mutex);
}

static void cdc_queue_reset(void) {
    mutex_enter_spin(&cdc_producer_mutex);
    mutex_enter_spin(&cdc_output_mutex);
    for (int i = 0; i < CDC_PRINTF_QSIZE; i++) cdc_tx.queue[i].state = CDC_MSG_FREE;
    cdc_tx.write_index = 0;
    cdc_tx.read_index = 0;
    cdc_tx.count = 0;
    cdc_tx.active = false;
    cdc_tx.length = 0;
    cdc_tx.offset = 0;
    mutex_exit(&cdc_output_mutex);
    mutex_exit(&cdc_producer_mutex);
}

// CDCへ文字列出力 + 書式化（64バイト分割出力対応 ※MAX256Byte）
// Tiny-USBのCDC出力はUSB規格の都合で1回の送信MAXは64Byteそのため分割して送付する。
void cdc_printf(const char *fmt, ...) {
    int index = cdc_queue_reserve();
    va_list args;
    va_start(args, fmt);                        // 可変引数開始
    vsnprintf(cdc_tx.queue[index].buf, CDC_PRINTF_BUF_SIZE, fmt, args);
    va_end(args);                               // 可変引数終了
    cdc_tx.queue[index].buf[CDC_PRINTF_BUF_SIZE-1] = 0;
    cdc_queue_publish(index, 0);
}

void cdc_bufOutput(int address,int len) {
    int offset = 0;                              // バッファ送信オフセット // 送信済みバイト数
    while (offset < len) {
        int chunk = ((len - offset) < CDC_PRINTF_BUF_SIZE) ? (len - offset) : CDC_PRINTF_BUF_SIZE; // 分割サイズ決定
        int index = cdc_queue_reserve();
        memcpy(cdc_tx.queue[index].buf, &slotMem[address + offset], chunk);
        cdc_queue_publish(index, chunk);
        offset += chunk;                           // オフセット進める
    }
    
}

int powerCheck(){
    // 電源ONかチェック
    if (sltPower == false) return CMD_FAIL;  // 電源OFF
    // 過電流時のフラグチェック
    if (overCurrent != false) return CMD_FAIL;                    // 過電流発生
    return CMD_OK;
}

void ledTask(bool ledChange){
    static int ledStatusOld = LED_STATUS_IDLE; // 直前表示状態保持
    static int ledStatuDelay = 0;             // アクセス表示保持カウンタ
    static factory_led_result_t factoryLedOld = FACTORY_LED_NONE;
    static uint32_t factoryLedNextMs = 0;
    static bool factoryLedOn = false;

    int ledStatus;

    if (factoryLedResult != FACTORY_LED_NONE) {
        uint32_t now = to_ms_since_boot(get_absolute_time());
        uint32_t interval = (factoryLedResult == FACTORY_LED_PASS) ? 500 : 250;
        if (factoryLedResult != factoryLedOld) {
            pio_sm_clear_fifos(pio, sm_ws2812);      // 虹色表示の未送信データを破棄
            factoryLedOld = factoryLedResult;
            factoryLedOn = true;
            factoryLedNextMs = now + interval;
            if (factoryLedResult == FACTORY_LED_PASS) put_pixel(urgb_u32(0x00, 0x00, 0x40));
            else put_pixel(urgb_u32(0x00, 0x40, 0x00));
        } else if ((int32_t)(now - factoryLedNextMs) >= 0) {
            factoryLedOn = !factoryLedOn;
            factoryLedNextMs = now + interval;
            if (factoryLedOn) {
                if (factoryLedResult == FACTORY_LED_PASS) put_pixel(urgb_u32(0x00, 0x00, 0x40));
                else put_pixel(urgb_u32(0x00, 0x40, 0x00));
            } else {
                put_pixel(urgb_u32(0x00, 0x00, 0x00));
            }
        }
        return;
    }
    if (factoryLedOld != FACTORY_LED_NONE) {
        factoryLedOld = FACTORY_LED_NONE;
        ledStatusOld = -1;                         // Factory表示から通常表示へ強制更新
        ledStatuDelay = 0;
    }
    factoryLedOld = FACTORY_LED_NONE;

    if (ledChange == true) ledStatusOld = LED_STATUS_IDLE;

    if (ledStatuDelay != 0 ) {
        ledStatuDelay--;               // タイマをデクリメント
//      ledStatus = ledStatusOld;      // タイマ動作中は前の表示継続
        return;
    }
    ledStatus = LED_STATUS_IDLE;
    if (tud_cdc_ready()) ledStatus = LED_STATUS_READY;

    if (sltPower == true){
        ledStatus = LED_STATUS_PON;                        // 電源 ON なら PON
        if (sltAcc == true) {
            ledStatuDelay = 50000;                         // アクセス時は一定時間 ACC 表示を維持
            ledStatus = LED_STATUS_ACC;                    // アクセス表示に設定
        }
    }

    if (ledStatusOld != ledStatus){                        // 状態変化時のみ出力更新
        if(ledStatus == LED_STATUS_IDLE)     put_pixel(urgb_u32(ledColorG[LED_STATUS_IDLE], ledColorR[LED_STATUS_IDLE], ledColorB[LED_STATUS_IDLE])); // LED 消灯
        if(ledStatus == LED_STATUS_READY)    put_pixel(urgb_u32(ledColorG[LED_STATUS_READY], ledColorR[LED_STATUS_READY], ledColorB[LED_STATUS_READY])); // READY 色
        if(ledStatus == LED_STATUS_PON)      put_pixel(urgb_u32(ledColorG[LED_STATUS_PON], ledColorR[LED_STATUS_PON], ledColorB[LED_STATUS_PON]));   // PON 色
        if(ledStatus == LED_STATUS_ACC)      put_pixel(urgb_u32(ledColorG[LED_STATUS_ACC], ledColorR[LED_STATUS_ACC], ledColorB[LED_STATUS_ACC]));   // ACC 色
        ledStatusOld = ledStatus;                        // 前回状態を更新
    }
}



// 七色の基本色を定義
typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
    char *name;
} COLOR;

const COLOR rainbow_colors[] = {
    {255, 0, 0},      // 赤
    {255, 165, 0},    // オレンジ
    {255, 255, 0},    // 黄
    {0, 255, 0},      // 緑
    {0, 255, 255},    // シアン
    {0, 0, 255},      // 青
    {128, 0, 128}     // 紫
};

#define NUM_COLORS 7
#define COLOR_TRANSITION_STEPS 30  // 各色への遷移ステップ数

// LED色をスムーズに遷移（0～255の値で進行）
void set_led_smooth_color(uint16_t progress) {
    // progressは0～(NUM_COLORS * COLOR_TRANSITION_STEPS - 1)の値
    uint16_t max_progress = NUM_COLORS * COLOR_TRANSITION_STEPS;
    progress = progress % max_progress;
    
    // 現在と次の色のインデックスを計算
    int current_color_idx = progress / COLOR_TRANSITION_STEPS;
    int next_color_idx = (current_color_idx + 1) % NUM_COLORS;
    int transition_step = progress % COLOR_TRANSITION_STEPS;
    
    // 遷移比率（0.0～1.0）
    float transition_ratio = (float)transition_step / COLOR_TRANSITION_STEPS;
    
    // 現在の色と次の色から線形補間
    COLOR current = rainbow_colors[current_color_idx];
    COLOR next = rainbow_colors[next_color_idx];
    
    // RGB値を線形補間
    uint8_t r = (uint8_t)(current.r + (next.r - current.r) * transition_ratio);
    uint8_t g = (uint8_t)(current.g + (next.g - current.g) * transition_ratio);
    uint8_t b = (uint8_t)(current.b + (next.b - current.b) * transition_ratio);
    
    ledColorR[LED_STATUS_PON] = r;
    ledColorG[LED_STATUS_PON] = g;
    ledColorB[LED_STATUS_PON] = b;
    ledTask(true);

}



// アドレス/バッファ検証ユーティリティ（不正時は false を返すよう修正）
bool z80AddressVaild(int address){
    if (address == -1)  return false;            // 未指定は無効
    if (address >= 0x10000) return false;        // 16bit 上限超過は無効
    return true;                                  // 正常
}


uint8_t slotVaild(int slot){
    if (slot == -1)  return defaultSlot;         // 指定無しはデフォルト
    else if ((slot ==  1)|| (slot ==  2))  return (uint8_t)slot; // 有効値は 1/2
    return 0;                                     // 不正値
}

bool bufAddressVaild(int address){
    if (address == -1)  return false;            // 未指定は無効
    if (address >= DATABUF_SIZE) return false;   // 範囲外は無効
    return true;                                  // 正常
}

// PCBリビジョン別のMemory/IOアクセス処理はslot_bus_*.cに分離。 */
// PCBリビジョン別GPIOテスト本体はfactory_test_*.cに分離

int gpio_test_sequence(void) {
    int result = CMD_OK;
    factoryLedResult = FACTORY_LED_NONE;

    cdc_printf("\n========================================\n");
    cdc_printf("Factory GPIO Test Started\n");
    cdc_printf("========================================\n\n");

    sltPower = true;                                       // 電源 ON フラグ
    SlotPowerON();
    busy_wait_ms(5);

    if (!pcbRevValid) {
        cdc_printf("PCB revision detection failed\n");
        result = CMD_FAIL;
        goto cleanup;
    }

    if (factory_gpio_test() != CMD_OK) {
        result = CMD_FAIL;
        goto cleanup;
    }
#if 0
    {
    cdc_printf("REV_B2 GPIO Pair List\n");
    for (int i = 0; i < NUM_GPIO_PAIRS; i++) {
        cdc_printf("GPIO%d(%s)-GPIO%d(%s)\n", gpio_pairs[i].gpio_out,
                   gpio_signal_name(gpio_pairs[i].gpio_out), gpio_pairs[i].gpio_check,
                   gpio_signal_name(gpio_pairs[i].gpio_check));
    }
    cdc_printf("\n");

    // ステップ1: GPIO7-47をすべて入力に設定
    cdc_printf("Switch GPIO7-47 to input mode...\n");
    for (uint pin = 7; pin <= 47; pin++) {
        // GPIO28-30は除外
        if (pin >= 28 && pin <= 30) {
            continue;
        }
        gpio_init(pin);
        gpio_set_dir(pin, GPIO_IN);
    }
    cdc_printf("Complete\n\n");
    busy_wait_ms(10);
    
    // GPIO組み合わせごとにテスト実行
    for (int i = 0; i < NUM_GPIO_PAIRS; i++) {
        uint pin_out = gpio_pairs[i].gpio_out;
        uint pin_check = gpio_pairs[i].gpio_check;
        
        cdc_printf("========================================\n");
        cdc_printf("Test %d/%d: GPIO%d(%s)-GPIO%d(%s)\n", i + 1, NUM_GPIO_PAIRS,
                   pin_out, gpio_signal_name(pin_out), pin_check, gpio_signal_name(pin_check));
        cdc_printf("========================================\n");
        
        // ステップ2: GPIO7-47がすべて1であることを確認
        cdc_printf("Verify all GPIO7-47 are high (1)...\n");
        bool all_high = true;
        for (uint pin = 7; pin <= 47; pin++) {
            if (pin >= 28 && pin <= 30) {
                continue;
            }
            if (!gpio_get(pin)) {
                cdc_printf("Error: GPIO%d = 0 (Expected: 1)\n", pin);
                all_high = false;
                break;
            }
        }
        
        if (!all_high) {
            cdc_printf("Test %d Failed: Step 2\n\n", i + 1);
            result = CMD_FAIL;
            goto cleanup;
        }
        cdc_printf("Complete: All GPIO are high\n");
        busy_wait_ms(50);
        
        // ステップ3: GPIO出力を0に設定
        cdc_printf("Switch GPIO%d to output mode and set to 0...\n", pin_out);
        gpio_init(pin_out);
        gpio_set_dir(pin_out, GPIO_OUT);
        gpio_put(pin_out, 0);
        busy_wait_ms(5);
        
        if (gpio_get(pin_out) != 0) {
            cdc_printf("Error: GPIO%d output value is not 0\n", pin_out);
            cdc_printf("Test %d Failed: Step 3\n\n", i + 1);
            result = CMD_FAIL;
            goto cleanup;
        }
        cdc_printf("GPIO%d = 0 Set Complete\n", pin_out);
//        busy_wait_ms(50);
        
        // ステップ4: GPIO checkが0であることを確認、それ以外が1であることを確認
        cdc_printf("Verify GPIO%d is low (0)...\n", pin_check);
        if (gpio_get(pin_check) != 0) {
            cdc_printf("Error: GPIO%d Expected: 0 (Actual: 1)\n", pin_check);
            cdc_printf("Test %d Failed: Step 4-1\n\n", i + 1);
            result = CMD_FAIL;
            goto cleanup;
        }
        cdc_printf("GPIO%d = 0 Verified\n", pin_check);
        
        cdc_printf("Verify GPIO%d, GPIO%d and others are high (1)...\n", pin_out, pin_check);
        bool other_all_high = true;
        for (uint pin = 7; pin <= 47; pin++) {
            if (pin >= 28 && pin <= 30) {
                continue;
            }
            if (pin == pin_out || pin == pin_check) {
                continue;
            }
            if (!gpio_get(pin)) {
                cdc_printf("[STEP 4] Error: GPIO%d = 0 (Expected: 1)\n", pin);
                other_all_high = false;
                break;
            }
        }
        
        if (!other_all_high) {
            cdc_printf("Test %d Failed: Step 4-2\n\n", i + 1);
            result = CMD_FAIL;
            goto cleanup;
        }
        cdc_printf("GPIO%d, GPIO%d and others all high verified\n", pin_out, pin_check);
//      busy_wait_ms(50);
        
        // ステップ5: GPIO出力を入力に切り替え
        cdc_printf("Switch GPIO%d to input mode...\n", pin_out);
        gpio_init(pin_out);
        gpio_set_dir(pin_out, GPIO_IN);
        cdc_printf("Complete\n");
        cdc_printf("Test %d: Success\n\n", i + 1);
//        busy_wait_ms(100);
    }
    }
#endif
    
    // ステップ6: LED & Current Sensor Check
    cdc_printf("========================================\n");
    cdc_printf("LED & Current Sensor Check\n");
    cdc_printf("-- Push OverCurrent SW--\n");
    cdc_printf("========================================\n");
    
    uint16_t color_progress = 0;

    // ステップ7: overCurrent == true かつ sltPower == false まで待機
    cdc_printf("Changing LED to rainbow colors, waiting for check...\n");
    while (!(overCurrent && !sltPower)) {
        set_led_smooth_color(color_progress);
        color_progress++;
        busy_wait_ms(2);
        
        // タイムアウト防止（シミュレーション用）
        if (color_progress > 5000) {
            cdc_printf("Timeout: Condition not met\n");
            result = CMD_FAIL;
            goto cleanup;
        }
    }
    cdc_printf("Complete\n");
    
    // ステップ8: テスト終了を表示
    cdc_printf("\n========================================\n");
    cdc_printf("ALL Test Finished (PASS) \n");
    cdc_printf("========================================\n");

cleanup:
    slot_bus_data_input();                           // データGPIOを安全な入力状態へ戻す
    SlotPowerOFF();
    sltPower = false;
    init_all_pins();                                // GPIOを通常動作時の設定へ復元
    pio_gpio_init(pio, CLOCK_PIN);                  // CLOCKのPIO機能を復元
    gpio_disable_pulls(CLOCK_PIN);
    pio_gpio_init(pio, WS2812_PIN);                 // Factory Testで解除したLEDのPIO機能を復元
    factoryLedResult = (result == CMD_OK) ? FACTORY_LED_PASS : FACTORY_LED_FAIL;

    return result;
}
// Factory Test               	FTST	cmd_readerFactoryTest      	FTST                                            	戻値: OK                      	Slotの電源を入れて、状態のセルフチェック,各信号の有効化,RESETをします。
int cmd_readerFactoryTest(const Command_t* cmd) {
    return gpio_test_sequence();
}

// Slot Power ON               	SPON	cmd_slotPowerOn      	SPON                                            	戻値: OK                      	Slotの電源を入れて、状態のセルフチェック,各信号の有効化,RESETをします。
int cmd_slotPowerOn(const Command_t* cmd) {
    uint64_t data_mask = 0;
    uint64_t address_mask = 0;
    factoryLedResult = FACTORY_LED_NONE;
    overCurrent = false;   
    gpio_set_oeover(39, DIR_OUTPUT);
    gpio_put(39, 0);        //SLT_RESET LOW                         // RESET を LOW にする
//    gpio_put(2, 0);         //CH217K EN# LOW                        // 電源制御 EN を Low に (ON)
    SlotPowerON();
    busy_wait_ms(100);                                              // 電源立ち上がり/安定待ち
    #if HWINFO_CURRENTSENSOR == 1                                     
    if (gpio_get(3) == 0){      // Over Current Check                // PWR_FLG チェック
//        SlotPowerOFF();

//        gpio_put(2, ~HWINFO_PWREN);         //CH217K EN# LOW                        // 電源制御 EN を Low に (ON)
//        gpio_put(2, 1);                                     // 異常時は EN を HIGH にして電源 OFF
        cdc_printf("Power ON Fail...\n");                      // 通知
        return CMD_FAIL;        
    };
    #endif
    #ifdef PCBVER_B 
    //-RevB
        address_mask = (((uint64_t) 0xff7f    << 34) | ((uint64_t) 0x7f    << 25) | ((uint64_t) 0xffff    << 9)); // アドレスマスク
    #endif
    #ifdef PCBVER_B2_F 
    // Rev B2-
       address_mask = (((uint64_t) 0x3f      << 34) | ((uint64_t) 0x9f    << 24) | ((uint64_t) 0xffff    << 8)); // データバスを除くアドレス・制御マスク
    #endif    
    data_mask    = ((uint64_t) 0xff      << 40);           // データマスク

    slot_bus_data_input();                                  // データピン入力
    slot_bus_control_write(address_mask, address_mask);

//    gpio_put_masked64(address_mask, address_mask);         // アドレスピン設定
    pio_sm_set_enabled(pio, sm_slotclk, true);             //Clock enable
    busy_wait_ms(10);                                      // 少し待つ
    gpio_put(39, 1);        //SLT_RESET High                        // RESET リリース
    gpio_set_oeover(39, DIR_INPUT);
    busy_wait_ms(5);
    sltPower = true;                                       // 電源 ON フラグ
    return CMD_OK;        
}

// Slot Reset                  	SRST	cmd_slotReset       	SRST                                            	戻値: OK                      	SlotのReset
int cmd_slotReset(const Command_t* cmd) {
    gpio_set_oeover(39, DIR_OUTPUT);
    gpio_put(39, 0);        //SLT_RESET LOW                         // RESET LOW
    busy_wait_ms(10);                                      // 10ms ウェイト
    gpio_put(39, 1);        //SLT_RESET High                        // RESET HIGH
    gpio_set_oeover(39, DIR_INPUT);
    return CMD_OK;        
}

// Slot Power OFF              	SPOFF	cmd_slotPowerOff    	SPOFF                                           	戻値: OK                      	Slotの電源をOFFにします。
int cmd_slotPowerOff(const Command_t* cmd) {
    uint64_t data_mask = 0;
    uint64_t address_mask = 0;

    factoryLedResult = FACTORY_LED_NONE;
    data_mask    = ((uint64_t) 0xff      << 40);           // データマスク
    #ifdef PCBVER_B 
    //-RevB
        address_mask = (((uint64_t) 0xff7f    << 34) | ((uint64_t) 0x7f    << 25) | ((uint64_t) 0xffff    << 9)); // アドレスマスク
    #endif
    #ifdef PCBVER_B2_F 
    // Rev B2-
       address_mask = (((uint64_t) 0x3f      << 34) | ((uint64_t) 0x9f    << 24) | ((uint64_t) 0xffff    << 8)); // データバスを除くアドレス・制御マスク
    #endif
    slot_bus_data_input();                                  // データピン入力
    slot_bus_control_write(address_mask, 0);

//    gpio_put_masked64(address_mask, address_mask);         // アドレス設定
    pio_sm_set_enabled(pio, sm_slotclk, false);             //Clock disable
    gpio_put(CLOCK_PIN, 0);  // GPIO7 を LOW に設定
    SlotPowerOFF();
//    gpio_put(2, 1);         //CH217K EN# HIGH                    // 電源 OFF
    busy_wait_ms(100);                                     // DisCharge                                      
    slot_bus_control_write(address_mask, 0);               // アドレスリセット
    sltPower = false;                                      // 電源フラグをクリア

    return CMD_OK;        
}
int cmd_loopScript(const Command_t* cmd)
{
    // パラメータ
    if (cmd->arg_val[0] == -1)  cmpLoopMax = CMP_LOOP;
    else                        cmpLoopMax = cmd->arg_val[0];
    return CMD_OK;         
};

// GPIO 割り込みハンドラ
void gpio_callback(uint gpio, uint32_t events) {
    uint64_t data_mask = 0;
    uint64_t address_mask = 0;

    if (gpio == 3 && (events & GPIO_IRQ_EDGE_FALL)) { // PWR_FLG のフォールで過電流と判断
        overCurrent = true;                            // フラグを立てる
        sltPower = false;                              // スロット電源フラグを 0 にする

        data_mask    = ((uint64_t) 0xff      << 40);   // データマスク
    #ifdef PCBVER_B 
    //-RevB
        address_mask = (((uint64_t) 0xff7f    << 34) | ((uint64_t) 0x7f    << 25) | ((uint64_t) 0xffff    << 9)); // アドレスマスク
    #endif
    #ifdef PCBVER_B2_F 
    // Rev B2-
       address_mask = (((uint64_t) 0x3f      << 34) | ((uint64_t) 0x9f    << 24) | ((uint64_t) 0xffff    << 8)); // データバスを除くアドレス・制御マスク
    #endif
        slot_bus_data_input();                          // データピン入力
        pio_sm_set_enabled(pio, sm_slotclk, false);             //Clock disable
        SlotPowerOFF();
        gpio_put(CLOCK_PIN, 0);  // GPIO7 を LOW に設定

        busy_wait_ms(1);
        slot_bus_control_write(address_mask, 0);       // アドレスリセット
        sltPower = false;

        // スイッチが押されたときにLEDの状態をトグル(立ち上がりエッジ)
        printf("Over Current!!\n");                    // デバッグ出力
    }
}

// ========================================
// スクリプト実行エンジン
// ========================================

/*
 * スクリプト形式:
 *  [Command],[Address(2Byte)],[DATA]...
 *  4バイト単位：[命令][上位Addr][下位Addr][Data]
 *
 * コマンド一覧:
 *  0x00: NOP        - 何もしない
 *  0x01: Read Mem   - slotReadData実行
 *  0x02: Write Mem  - slotWriteData実行
 *  0x03: Read IO    - slotReadIO実行
 *  0x04: Write IO   - slotWriteIO実行
 *  0x05: Wait       - addressで指定したms時間待機
 *  0x06: Compare    - lastDataとdataを比較→一致なら次の命令をスキップ
 *  0x07: AND        - lastData & dataを計算→Zeroなら次の命令をスキップ
 *  0x08: OR         - lastData | dataを計算→Zeroなら次の命令をスキップ
 *  0x09: XOR        - lastData ^ dataを計算→Zeroなら次の命令をスキップ
 *  0x0A: JMP        - data値だけ命令をスキップ（0x00-7F=先/0x80-FF=前）
 *  0x0B: PUSH       - lastDataをBufferのaddressに指定された場所に書き込みます。
 *  0xFE: Abort      - スクリプト実行を失敗で終了
 *  0xFF: End        - スクリプト実行を成功で終了
 */

int executeCommands(uint8_t *slotMem, size_t bufSize, uint16_t startAddress,uint8_t slot) {
    execState.instructionPC = 0;
    execState.isWaiting = 0;
    execState.waitEndTime = 0;

    lastError = 0;
    
    // グローバル統計変数をリセット
    passCount = 0;
    errCount = 0;
    
    int i = startAddress;                         // Issue #7: 10000hで実行位置を巻き戻さない
    uint32_t loopCount = 0;                       // Issue #9: 設定上限と同じ幅で比較する
    
    while (i < bufSize) {
        uint8_t command = slotMem[i];
        uint16_t address = 0;
        uint8_t data = 0;
        
        // フォーマット: [命令コード][アドレス上位][アドレス下位][データ]
        if (i + 3 < bufSize) {
            address = ((uint16_t)slotMem[i + 1] << 8) | slotMem[i + 2];
            data = slotMem[i + 3];
        }
        
        uint8_t commandCode = command;
        
        int cmdResult = CMD_OK;
        uint8_t readData = 0;
        
        switch (commandCode) {
            case 0x00:  // NOP
                // なにもしない
                if (comdbgFlag) printf("NOP\n");
                break;
                
            case 0x01:  // Read Memory
                 cmdResult = slotReadData(slot, address, &readData);
                if (cmdResult == CMD_OK) {
                    if (comdbgFlag) printf("%d: Read Memory %x:%x\n",i,address, readData);
                    execState.lastData = readData;
                }
                break;
                
            case 0x02:  // Write Memory
                cmdResult = slotWriteData(slot, address, data);
                if (cmdResult == CMD_OK) {
                    if (comdbgFlag) printf("%d: Write Memory %x:%x\n",i,address, data);
                    execState.lastData = data;
                }
                break;
                
            case 0x03:  // Read IO
                cmdResult = slotReadIO(address, &readData);
                if (cmdResult == CMD_OK) {
                    if (comdbgFlag) printf("%d: Read IO %x:%x\n",i,address, readData);
                    execState.lastData = readData;
                }
                break;
                
            case 0x04:  // Write IO
                cmdResult = slotWriteIO(address, data);
                if (cmdResult == CMD_OK) {
                    if (comdbgFlag) printf("%d: Write IO %x:%x\n",i,address, data);
                    execState.lastData = data;
                }
                break;
                
            case 0x05:  // Wait
                if (comdbgFlag) printf("Wait\n");

                if (!execState.isWaiting) {
                    // Wait開始、addressをマイクロ秒として使用
                    execState.waitEndTime = time_us_32() + address;
                    execState.isWaiting = 1;
                }
                
                // Wait終了時刻に達するまでループ
                while (time_us_32() < execState.waitEndTime) {
                    // ビジーウェイト
                }
                execState.isWaiting = 0;
                break;
                
            case 0x06:  // Compare
                if (comdbgFlag) printf("%d: Compare %x=%x\n",i,execState.lastData,data);

                loopCount++;
                if (execState.lastData == data) {
                    loopCount = 0;
                    i += 4;  // 次の命令をスキップ
                }
                if (loopCount != 0 && loopCount >= cmpLoopMax){   // 夜間試験3-9: LSCR,0で無限ループにしない(成立時=0は対象外 レビュー#3)
                    if (comdbgFlag) printf("Loop Out Error\n");
                    lastError = ERR_LOOP_OUT;
                    errCount = execState.instructionPC;
                    return CMD_FAIL;
                }
                break;
                
            case 0x07:  // AND
                if (comdbgFlag) printf("%d: AND %x=%x\n",i,execState.lastData,data);

                loopCount++;
                if ((execState.lastData & data) == 0) {
                    loopCount = 0;
                    i += 4;  // 次の命令をスキップ
                }
                if (loopCount != 0 && loopCount >= cmpLoopMax){   // 夜間試験3-9: LSCR,0で無限ループにしない(成立時=0は対象外 レビュー#3)
                    if (comdbgFlag) printf("Loop Out Error\n");
                    lastError = ERR_LOOP_OUT;
                    errCount = execState.instructionPC;
                    return CMD_FAIL;
                }
                break;
                
            case 0x08:  // OR
                if (comdbgFlag) printf("%d: OR %x=%x\n",i,execState.lastData,data);

                loopCount++;
                if ((execState.lastData | data) == 0) {
                    loopCount = 0;
                    i += 4;  // 次の命令をスキップ
                }
                if (loopCount != 0 && loopCount >= cmpLoopMax){   // 夜間試験3-9: LSCR,0で無限ループにしない(成立時=0は対象外 レビュー#3)
                    if (comdbgFlag) printf("Loop Out Error\n");
                    lastError = ERR_LOOP_OUT;
                    errCount = execState.instructionPC;
                    return CMD_FAIL;
                }
                break;
                
            case 0x09:  // XOR
                if (comdbgFlag) printf("%d: XOR %x=%x\n",i,execState.lastData,data);

                loopCount++;
                if ((execState.lastData ^ data) == 0) {
                    loopCount = 0;
                    i += 4;  // 次の命令をスキップ
                }
                if (loopCount != 0 && loopCount >= cmpLoopMax){   // 夜間試験3-9: LSCR,0で無限ループにしない(成立時=0は対象外 レビュー#3)
                    if (comdbgFlag) printf("Loop Out Error\n");
                    lastError = ERR_LOOP_OUT;
                    errCount = execState.instructionPC;
                    return CMD_FAIL;
                }
                break;
                
            case 0x0A:  // JMP
                if (comdbgFlag) printf("%d: JMP\n",i);

                if (data < 0x80) {
                    i += (data * 4);  // 先の命令へジャンプ
                } else {
                    int jumpBack = ((int)data - 256) * 4;
                    if (i + jumpBack < 0) {
                        if (comdbgFlag) printf("Out of Bounds\n");
                        lastError = ERR_OUT_OF_BOUNDS;
                        errCount = execState.instructionPC;
                        return CMD_FAIL;
                    }
                    i += jumpBack;  // 前の命令へジャンプ
                }
                i -= 4;  // ループ終了時の i += 4 と相殺
                break;

            case 0x0B:  // PUSH
                if (comdbgFlag) printf("%d: PUSH  %x=%x\n",i,address,execState.lastData);
                slotMem[address] = execState.lastData;

                break;

            case 0xFE:  // Abort Script(Fail)
                if (comdbgFlag) printf("Abort Script(Fail)\n");
                passCount = execState.instructionPC;
                return CMD_FAIL;

            case 0xFF:  // End of Data
                if (comdbgFlag) printf("End Script(PASS)\n");
                passCount = execState.instructionPC;
                return CMD_OK;
                
            default:
                if (comdbgFlag) printf("Script Error\n");
                lastError = ERR_INVALID_COMMAND;
                errCount = execState.instructionPC;
                return CMD_FAIL;
        }
        
        // 関数実行エラーチェック
        if (cmdResult != CMD_OK) {
            lastError = ERR_FUNCTION_FAILED;
            errCount = execState.instructionPC;
            return CMD_FAIL;
        }
        
        i += 4;  // 次の命令へ
        execState.instructionPC++;
    }
    
    passCount = execState.instructionPC;
    return CMD_OK;
}


void init_all_pins(void) {
    uint64_t out_mask = 0;
    uint64_t in_mask = 0;
    for (int i = 0; i < NUM_PINS; i++) {
        gpio_init(board_pins[i].gpio_num);           // GPIO 初期化 // ports.c の配列を使用
        if(board_pins[i].dir == DIR_OUTPUT) {
            out_mask |= (1ULL << board_pins[i].gpio_num); // 出力マスクに追加
            gpio_set_pulls(board_pins[i].gpio_num,false,false); // プル無し
            gpio_set_drive_strength (board_pins[i].gpio_num,GPIO_DRIVE_STRENGTH_4MA); // ドライブ強度設定
        } else {
            in_mask |= (1ULL << board_pins[i].gpio_num);  // 入力マスクに追加
        }
    }
    gpio_set_dir_out_masked64(out_mask);           // output一括設定
    gpio_set_dir_in_masked64(in_mask);             // input一括設定

#ifdef PCBVER_B2_F
    // GPIO5/6をPullup入力にし、初期値とGPIO6 Low出力への追従からREV_Fを判定する
    gpio_set_dir(5, GPIO_IN);
    gpio_set_dir(6, GPIO_IN);

    gpio_set_pulls(5,true,false);
    gpio_set_pulls(6,true,false);
    busy_wait_us(10);
    pcbRevValid = true;
    bool gpio5 = gpio_get(5);
    bool gpio6 = gpio_get(6);
    if (!gpio5) {
        pcbRevF = !gpio6;                          // 00: REV_F、01: REV_B2
    } else if (gpio6) {
        gpio_put(6, 0);
        gpio_set_dir(6, GPIO_OUT);
        busy_wait_us(10);
        pcbRevF = (gpio_get(5) == 0);              // GPIO5がLowへ追従すればREV_F
    } else {
        pcbRevF = false;                           // 10はREV_B2として扱う
    }
    gpio_set_dir(6, GPIO_IN);                      // SLT_SW2入力へ戻す
    gpio_set_pulls(6,true,false);
#endif
    gpio_set_pulls(4,true,false);                  //SW1 PULLUP
    gpio_set_pulls(5,true,false);                  //SW2 PULLUP

    slot_bus_select(pcbRevF);                         // 起動時にボード別アクセス関数を選択
    factory_test_select(pcbRevF);                    // 起動時にボード別出荷テストを選択
    slot_bus_init_pins(out_mask);                    // ボード別のGPIO初期値を設定
    SlotPowerOFF();         //CH217K EN# High       // 電源制御デフォルト
//    gpio_put(2, 0);         //CH217K EN# High       // 電源制御デフォルト
//    gpio_put(2, 1);         //CH217K EN# High       // 電源制御デフォルト
    gpio_put(7, 1);         //PSG EN                // PSG 有効化
#if HWINFO_CURRENTSENSOR == 1
    gpio_set_irq_enabled_with_callback(3, GPIO_IRQ_EDGE_FALL, true, &gpio_callback); // PWR_FLG の割り込み登録
#endif
}

int is_hex_digit(char c) {
    return
        (c >= '0' && c <= '9') ||
        (c >= 'A' && c <= 'F') ||
        (c >= 'a' && c <= 'f');
}
// 16進文字列チェック＆変換
// s: 入力文字列
// *val: 変換結果出力（成功時のみ）
// 戻り値: 1=成功, 0=不正（桁不正, "G"～など）
int parse_hex_string(const char *s, int *val) {
    if (s == NULL || *s == '\0') {                 // NULL または空文字列のとき
        *val = 0;                                   // 0 を返す (既定)
        return 1;                                   // 成功扱い
    }
    size_t start = 0;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) { // 0x プレフィックス対応
        start = 2;
        if (s[2] == '\0') return 0;                 // "0x" のみは不正
    }
    for (size_t i = start; s[i]; ++i) {             // 文字ごとに 16 進判定
        if (!is_hex_digit(s[i])) return 0;          // 不正文字があれば失敗
    }
    // 夜間試験3-2: 80000000h以上が負値になりバッファ外を書換えるため、sscanfを使わず上限で飽和させる
    int v = 0;
    for (size_t i = start; s[i]; ++i) {
        int c = toupper((unsigned char)s[i]);
        v = (v << 4) | ((c <= '9') ? (c - '0') : (c - 'A' + 10));
        if (v >= HEX_ARG_LIMIT) { v = HEX_ARG_LIMIT; break; }
    }
    *val = v;                                       // 結果格納
    return 1;                                       // 成功
}

int cmd_hwVersion(const Command_t* cmd) {
   cdc_printf("HARDWARE NAME : %s\n",HW_NAME);      // ハード名/バージョン出力
   cdc_printf("HARDWARE VER : %s\n",HW_VERSION);      // ハード名/バージョン出力
   cdc_printf("FIRMWARE VER : %s\n",PROJECT_VERSION);     // Firmware Version
   return CMD_OK;                                  // 成功
}
// HW information              	HINF	cmd_hwInfomation    	HINF                                            	戻値: Hardware 情報   + OK    	Hardware Information
int cmd_hwInfomation(const Command_t* cmd) {
   cdc_printf("SLOTNUM,%d\n",HWINFO_SLOTNUM);      // スロット数出力
   cdc_printf("SLOTPHY,%d\n",HWINFO_SLOTPHY);      // 基本スロットの物理割り付け情報
   cdc_printf("POWERCTRL,%d\n",HWINFO_POWERCTRL);  // 電源制御有無出力
   cdc_printf("CURRENTSENSOR,%d\n",HWINFO_CURRENTSENSOR); // 電流センサ有無
   cdc_printf("PWR12V,%d\n",HWINFO_PWR12V);        // 12V 電源有無
   cdc_printf("SLOTCLOCK,%d\n",HWINFO_SLOTCLOCK);  // スロットクロック供給有無
   cdc_printf("LINEOUT,%d\n",HWINFO_LINEOUT);      // LineOut 有無
   cdc_printf("PSGUNIT,%d\n",HWINFO_PSGUNIT);      // PSG ユニット有無
   cdc_printf("LFCR,%d\n",crlfFlag);               // CRLF フラグ出力
   cdc_printf("COMDBG,%d\n",comdbgFlag);           // シリアルポートに対するデバッグ出力フラグ
   cdc_printf("SCRLOOP,%d\n",cmpLoopMax);          // スクリプトのLOOP回数
   cdc_printf("MEMWAIT,%d\n",memWait);          // Memory アクセスWait CMDtoCMD
   cdc_printf("RDWAIT,%d\n",rdWait);          // Memory アクセスWait Read
   cdc_printf("WRWAIT,%d\n",wrWait);          // Memory アクセスWait Write
   cdc_printf("P6MODDE,%d\n",p6_16kbMode);          // PC6001 mode flag
   cdc_printf("BRCVTO,%d\n",brcvTimeoutMs);         // 夜間試験3-10: BRCV本体の途切れタイムアウト(ms)
   return CMD_OK;
}

int null_format(const Command_t* cmd) {
    cdc_printf("NULL [%s] [%s] [%x][%x][%x][%x]\n", cmd->cmd,cmd->arg, cmd->arg_val[0],cmd->arg_val[1],cmd->arg_val[2],cmd->arg_val[3]); // デバッグ出力
    return 0;
}

int cmd_hset(const Command_t* cmd) {

    switch (cmd->arg_val[0]){
        case HSET_ADDRESS_MEMWAIT:
            if (cmd->arg_val[1] == -1) memWait = HSET_DEFNUM_MEMWAIT;
            else memWait = cmd->arg_val[1];
            return CMD_OK;
            break;

        case HSET_ADDRESS_RDWAIT:
            if (cmd->arg_val[1] == -1) rdWait = HSET_DEFNUM_RDWAIT;
            else rdWait = cmd->arg_val[1];
            return CMD_OK;
            break;

        case HSET_ADDRESS_WRWAIT:
            if (cmd->arg_val[1] == -1) wrWait = HSET_DEFNUM_WRWAIT;
            else wrWait = cmd->arg_val[1];
            return CMD_OK;
            break;

        case HSET_ADDRESS_P6MODE:
            if (cmd->arg_val[1] == -1) p6_16kbMode = HSET_DEFNUM_P6MODE;
            else if (cmd->arg_val[1] >= 1) p6_16kbMode = true;
            else p6_16kbMode = false;
            return CMD_OK;
            break;

        case HSET_ADDRESS_BRCVTO:                   // 夜間試験3-10: BRCV本体の途切れタイムアウト(ms)、0で無効
            if (cmd->arg_val[1] == -1) brcvTimeoutMs = HSET_DEFNUM_BRCVTO;
            else if (cmd->arg_val[1] > HSET_MAX_BRCVTO) return CMD_FAIL;
            else brcvTimeoutMs = (uint32_t)cmd->arg_val[1];
            return CMD_OK;
            break;
    }
    return CMD_FAIL;
}

// HW Status                   	HSTS	cmd_hwIntenalStatus 	HSTS                                            	戻値: 内部STATUS  + OK        	SlotのCMD実行状態を表示
int cmd_hwIntenalStatus(const Command_t* cmd) {
   cdc_printf("%d\n",count-1);                     // キュー残数表示 (自明ではないので注意)
   if (errCount != 0) return CMD_FAIL;             // エラーありなら FAIL を返す
   return CMD_OK;
}

// BUFFER Clear                	BCLR	cmd_bufClear        	BCLR(, [Buffer Address],[Length],[Data])          	戻値: OK                      	Buffer RAMのClear
int cmd_bufClear(const Command_t* cmd) {
    int startAddress;
    int length;
    int fillData;
    int i;

    // パラメータ
    if (cmd->arg_val[0] == -1)  startAddress = 0;   // 第1パラが無ければ先頭
    else                        startAddress = cmd->arg_val[0]; // 指定があれば使用
    if (startAddress >= DATABUF_SIZE) return CMD_FAIL; // 範囲チェック

    if (cmd->arg_val[1] == -1)  length = DATABUF_SIZE; // length 指定なし => 全域
    else                        length = cmd->arg_val[1];

    if (cmd->arg_val[2] == -1)  fillData = 0xff; // fill デフォルト 0xff
    else                        fillData = cmd->arg_val[2];

    if (startAddress + length >= DATABUF_SIZE)  length = DATABUF_SIZE - startAddress; // Issue #6: バッファ末尾までに補正
 
    for (i = startAddress ; i < (startAddress + length) ; i++){
        slotMem[i] = (uint8_t)fillData;          // 指定値で埋める
    }
    return CMD_OK;
}

// BUFFER Script            BSCR    cmd_bufScript           BSCR,[Buffer Address](,[SLOT])	                        戻値: OK/FAIL           Bufferの上のScriptを実行します。                  	
int cmd_bufScript(const Command_t* cmd) {
    int startAddress;
    int length;
    int i;
    uint8_t slot;

    // パラメータ
    if (cmd->arg_val[0] == -1)  startAddress = 0; // デフォルト 0
    else                        startAddress = cmd->arg_val[0];

    slot = slotVaild(cmd->arg_val[1]);
    if (slot == 0) {
        return CMD_FAIL;
    }


    if (startAddress < 0 || startAddress >= sizeof(slotMem)) return CMD_FAIL; // Issue #8
    return executeCommands(slotMem, sizeof(slotMem),startAddress,slot); // Issue #8: 絶対終了位置を渡す
}


// BUFFER Dump                 	BDMP	cmd_bufDump         	BDMP,[Buffer Address]                           	戻値: 128Byte DUMP値 +OK      	Bufferのデータ内容の表示(DEBUG用)
int cmd_bufDump(const Command_t* cmd) {
    int startAddress;
    int length;
    int i;

    // パラメータ
    if (cmd->arg_val[0] == -1)  startAddress = 0; // デフォルト 0
    else                        startAddress = cmd->arg_val[0];
    if (cmd->arg_val[1] == -1)  length = 128;    // デフォルト 128 bytes
    else                        length = cmd->arg_val[1];

    for (size_t i = startAddress; i < (startAddress + length); i += 16) {
        if (i < DATABUF_SIZE) cdc_printf("%08X  ", (unsigned int)(i)); // アドレス表示
        for (size_t j = 0; j < 16; j++) {
            if (i + j < (startAddress + length)) {
                if((i + j) < DATABUF_SIZE) cdc_printf("%02X ", slotMem[i + j]); // 16進表示
            } else {
                cdc_printf("   "); // 埋めスペース
            }
        }
        cdc_printf(" ");
        for (size_t j = 0; j < 16; j++) {
            if ((i + j) < (startAddress + length)) {
                if((i + j) < DATABUF_SIZE) {
                    uint8_t c = slotMem[i + j];
                    cdc_printf("%c", (c >= 0x20 && c <= 0x7E) ? c : '.'); // ASCII 表示（印字可能か）
                }
            } else {
                cdc_printf(" ");
            }
        }
        if (i < DATABUF_SIZE) cdc_printf("\n"); // 行末改行
    }
    return CMD_OK;
}

// Slot Select                 	SSEL	cmd_slotSelect      	SSEL,[Slot]                                     	戻値: なし                    	Slot選択
int cmd_slotSelect(const Command_t* cmd) {
    if (cmd->arg_val[0] == -1)  return CMD_FAIL;  // 引数必須
    if ((cmd->arg_val[0] ==  1)|| (cmd->arg_val[0] ==  2))  {
        defaultSlot = (uint8_t)cmd->arg_val[0];   // デフォルトスロットを設定
        return CMD_OK;
    }else{
        return CMD_FAIL;
    }
}

// Slot Mem Write               	SMWR	cmd_slotWriteMem     	SMWR,[Address](,[Data],[Slot])                         	戻値: Read値（ASCII16進) +OK  	Slotから1Byte Readします
int cmd_slotWriteMem(const Command_t* cmd) {
    uint16_t address;
    uint8_t slot;
    uint8_t data;

    if (!z80AddressVaild(cmd->arg_val[0]))  return CMD_FAIL; // アドレス判定
    address = (uint16_t)cmd->arg_val[0];

    if (cmd->arg_val[1] < 0 || cmd->arg_val[1] > 0xff) return CMD_FAIL; // Issue #11: byte範囲外の書込みを拒否
    data = (uint8_t) cmd->arg_val[1];

    slot = slotVaild(cmd->arg_val[2]);
    if (slot == 0) return CMD_FAIL;                         // スロット不正
    if (displayFlag == true) cdc_printf("%04x : %02x\n",address,data);               // デバッグ出力
    if (slotWriteData(slot, address, data) != CMD_OK) return CMD_FAIL; // 実書き込み
    return CMD_OK;
}

// Slot Mem Read               	SMRD	cmd_slotReadMem     	SMRD,[Address](,[Slot])                         	戻値: Read値（ASCII16進) +OK  	Slotから1Byte Readします
int cmd_slotReadMem(const Command_t* cmd) {
    uint16_t address;
    uint8_t slot;
    uint8_t data;

    if (!z80AddressVaild(cmd->arg_val[0]))  return CMD_FAIL; // アドレス判定
    address = (uint16_t)cmd->arg_val[0];

    slot = slotVaild(cmd->arg_val[1]);                     // スロット判定
    if (slot == 0) return CMD_FAIL;

    if (slotReadData(slot, address, &data) != CMD_OK) return CMD_FAIL; // 実読出し
    cdc_printf("%04x : %02x\n",address,data);               // 出力
    return CMD_OK;
}

// Slot Mem Read(M1)               	SMMR	cmd_slotM1Read     	SMMR,[Address](,[Slot])                         	戻値: Read値（ASCII16進) +OK  	Slotから1Byte Readします(M1サイクル)
int cmd_slotM1Read(const Command_t* cmd) {
    uint16_t address;
    uint8_t slot;
    uint8_t data;

    if (!z80AddressVaild(cmd->arg_val[0]))  return CMD_FAIL; // アドレス判定
    address = (uint16_t)cmd->arg_val[0];

    slot = slotVaild(cmd->arg_val[1]);                     // スロット判定
    if (slot == 0) return CMD_FAIL;

    if (slotM1ReadData(slot, address, &data) != CMD_OK) return CMD_FAIL; // 実読出し
    cdc_printf("%04x : %02x\n",address,data);               // 出力
    return CMD_OK;
}

// BUFFER Dump (スロット直接読み出し)
int cmd_slotM1Dump(const Command_t* cmd) {
    int startAddress;
    int length;
    int slot;
    uint8_t data;

    // パラメータ
    if (cmd->arg_val[0] == -1)  startAddress = 0;
    else                        startAddress = cmd->arg_val[0];

    if (!z80AddressVaild(startAddress))  return CMD_FAIL;   // アドレス検査

    if (cmd->arg_val[1] == -1)  length = 128;
    else                        length = cmd->arg_val[1];

    if (length < 0) return CMD_FAIL;
    if (length > DATABUF_SIZE - startAddress) length = DATABUF_SIZE - startAddress; // Issue #12: FFFFhで読出し終了

    slot = slotVaild(cmd->arg_val[2]);                      // スロット取得

    for (size_t i = startAddress; i < (startAddress + length); i += 16) {
        if (i < DATABUF_SIZE) cdc_printf("%08X  ", (unsigned int)(i)); // 行先頭にアドレス出力
        for (size_t j = 0; j < 16; j++) {
            if (i + j < (startAddress + length)) {
                if (slotM1ReadData(slot, (i+j), &data) != CMD_OK) return CMD_FAIL; // 1byte 読み出し
                if((i + j) < DATABUF_SIZE) cdc_printf("%02X ", data);            // 16 進表示
            } else {
                cdc_printf("   ");
            }
        }
        cdc_printf(" ");
        for (size_t j = 0; j < 16; j++) {
            if ((i + j) < (startAddress + length)) {
                if((i + j) < DATABUF_SIZE) {
                    if (slotM1ReadData(slot, (i+j), &data) != CMD_OK) return CMD_FAIL; // 再読出し（可読性のため）
                    cdc_printf("%c", (data >= 0x20 && data <= 0x7E) ? data : '.'); // ASCII 表示
                }
            } else {
                cdc_printf(" ");
            }
        }
        if (i < DATABUF_SIZE) cdc_printf("\n"); // 行末改行
    }
    return CMD_OK;
}

// BUFFER Dump (スロット直接読み出し)
int cmd_slotDump(const Command_t* cmd) {
    int startAddress;
    int length;
    int slot;
    uint8_t data;

    // パラメータ
    if (cmd->arg_val[0] == -1)  startAddress = 0;
    else                        startAddress = cmd->arg_val[0];

    if (!z80AddressVaild(startAddress))  return CMD_FAIL;   // アドレス検査

    if (cmd->arg_val[1] == -1)  length = 128;
    else                        length = cmd->arg_val[1];

    if (length < 0) return CMD_FAIL;
    if (length > DATABUF_SIZE - startAddress) length = DATABUF_SIZE - startAddress; // Issue #12: FFFFhで読出し終了

    slot = slotVaild(cmd->arg_val[2]);                      // スロット取得

    for (size_t i = startAddress; i < (startAddress + length); i += 16) {
        if (i < DATABUF_SIZE) cdc_printf("%08X  ", (unsigned int)(i)); // 行先頭にアドレス出力
        for (size_t j = 0; j < 16; j++) {
            if (i + j < (startAddress + length)) {
                if (slotReadData(slot, (i+j), &data) != CMD_OK) return CMD_FAIL; // 1byte 読み出し
                if((i + j) < DATABUF_SIZE) cdc_printf("%02X ", data);            // 16 進表示
            } else {
                cdc_printf("   ");
            }
        }
        cdc_printf(" ");
        for (size_t j = 0; j < 16; j++) {
            if ((i + j) < (startAddress + length)) {
                if((i + j) < DATABUF_SIZE) {
                    if (slotReadData(slot, (i+j), &data) != CMD_OK) return CMD_FAIL; // 再読出し（可読性のため）
                    cdc_printf("%c", (data >= 0x20 && data <= 0x7E) ? data : '.'); // ASCII 表示
                }
            } else {
                cdc_printf(" ");
            }
        }
        if (i < DATABUF_SIZE) cdc_printf("\n"); // 行末改行
    }
    return CMD_OK;
}

// Slot Mem Transfer Read      	SMTR	cmd_slotReadTransfer	SMTR,[Address](,[Length],[Buffer Address],[Slot])	戻値: なし                    	SlotからBufferへ一括Readします
int cmd_slotReadTransfer(const Command_t* cmd) {
    int bufAddress;
    uint16_t slotAddress;
    int length;
    int i;
    uint8_t slot;
    uint8_t data;

    // パラメータ
    if (!z80AddressVaild(cmd->arg_val[0]))  {
        return CMD_FAIL;
    }
    slotAddress = (uint16_t)cmd->arg_val[0]; // スロット側の開始アドレス

    if (cmd->arg_val[1] == -1)  length = DATABUF_SIZE; // length デフォルト
    else                        length = cmd->arg_val[1];

    if (cmd->arg_val[2] == -1)  bufAddress = 0;        // バッファ先頭デフォルト
    else                        bufAddress = cmd->arg_val[2];

    if (cmd->arg_val[2] >= DATABUF_SIZE) {
        return CMD_FAIL;
    }
    if (bufAddress + length >= DATABUF_SIZE)  length = DATABUF_SIZE - bufAddress; // 範囲補正

    slot = slotVaild(cmd->arg_val[3]);                    // スロット判定
    if (slot == 0) {
        return CMD_FAIL;
    }
    
    for (i = bufAddress ; i < (bufAddress + length) ; i++){
        if (slotReadData(slot, slotAddress, &data) != CMD_OK) { // 1バイト読んで
            return CMD_FAIL;
        }
//        if (i==0) printf ("SM0:%02x %d,%04X",data,slot,slotAddress);    //debugd
//        if (i==1) printf ("SM1:%02x %d,%04X",data,slot,slotAddress);    //debugd
        slotMem[i] = data;                     // バッファへ格納
        slotAddress++;                         // スロット側アドレスインクリメント
    }
    return CMD_OK;
}

// Slot Mem Transfer Write     	SMTW	cmd_slotWriteTransfer	SMTW,[Address],[Length],[Buffer Address](,[Slot])	戻値: なし                    	BufferからSlotへ一括Writeします
int cmd_slotWriteTransfer(const Command_t* cmd) {
    int bufAddress;
    uint16_t slotAddress;
    int length;
    int i;
    uint8_t slot;
    uint8_t data;

    // パラメータ
    if (!z80AddressVaild(cmd->arg_val[0]))  {
        return CMD_FAIL;
    }
    slotAddress = (uint16_t)cmd->arg_val[0];

    if (cmd->arg_val[1] == -1)  length = DATABUF_SIZE;
    else                        length = cmd->arg_val[1];

    if (cmd->arg_val[2] == -1)  bufAddress = 0;
    else                        bufAddress = cmd->arg_val[2];

    if (cmd->arg_val[2] >= DATABUF_SIZE) {
        return CMD_FAIL;
    }
    if (bufAddress + length >= DATABUF_SIZE)  length = DATABUF_SIZE - bufAddress; // 補正

    slot = slotVaild(cmd->arg_val[3]);
    if (slot == 0) {
        return CMD_FAIL;
    }
    
    for (i = bufAddress ; i < (bufAddress + length) ; i++){
        data = slotMem[i];                       // バッファから読み出し
        if (slotWriteData(slot, slotAddress, data) != CMD_OK) { // スロットに書き込み
            return CMD_FAIL;
        }
        slotAddress++;
    }
    return CMD_OK;
}

// IO Transfer Read            	IOTR	cmd_io2buf          	IOTR,[IO],[Buffer Address],[Num]                	戻値: なし                    	IOへBufferへ一括Readします
int cmd_io2buf(const Command_t* cmd) {
    int bufAddress;
    uint16_t slotAddress;
    int length;
    int i;
    uint8_t data;
    bool incIOaddress;

    // パラメータ
    if (!z80AddressVaild(cmd->arg_val[0]))  {
        return CMD_FAIL;
    }
    slotAddress = (uint16_t)cmd->arg_val[0]; // IO 番号

    if (cmd->arg_val[1] == -1)  length = DATABUF_SIZE;
    else                        length = cmd->arg_val[1];

    if (cmd->arg_val[2] == -1)  bufAddress = 0;
    else                        bufAddress = cmd->arg_val[2];

    if (cmd->arg_val[2] >= DATABUF_SIZE) {
        return CMD_FAIL;
    }

    if (cmd->arg_val[3] == -1)  incIOaddress = false;
    else                        incIOaddress = true;

    if (bufAddress + length >= DATABUF_SIZE)  length = DATABUF_SIZE - bufAddress; // 補正

    for (i = bufAddress ; i < (bufAddress + length) ; i++){
        if (slotReadIO(slotAddress, &data) != CMD_OK) { // IO 読み出し
            return CMD_FAIL;
        }
        slotMem[i] = data;                             // バッファへ格納
        if (incIOaddress) slotAddress++;
    }
    return CMD_OK;
}

// IO Transfer Write           	IOTW	cmd_io2buf          	IOTW,[Buffer Address],[IO],[Num]                	戻値: なし                    	BufferからIOへ一括Writeします
int cmd_buf2io(const Command_t* cmd) {
    int bufAddress;
    uint16_t slotAddress;
    int length;
    int i;
    uint8_t data;
    bool incIOaddress;

    // パラメータ
    if (!z80AddressVaild(cmd->arg_val[0]))  {
        return CMD_FAIL;
    }
    slotAddress = (uint16_t)cmd->arg_val[0]; // IO 番号

    if (cmd->arg_val[1] == -1)  length = DATABUF_SIZE;
    else                        length = cmd->arg_val[1];

    if (cmd->arg_val[2] == -1)  bufAddress = 0;
    else                        bufAddress = cmd->arg_val[2];

    if (cmd->arg_val[2] >= DATABUF_SIZE) {
        return CMD_FAIL;
    }

    if (cmd->arg_val[3] == -1)  incIOaddress = false;
    else                        incIOaddress = true;


    if (bufAddress + length >= DATABUF_SIZE)  length = DATABUF_SIZE - bufAddress; // 補正

    for (i = bufAddress ; i < (bufAddress + length) ; i++){
        
        data = slotMem[i];                             // バッファから読み出し
        if (slotWriteIO(slotAddress, data) != CMD_OK) { // IO に書き込み
            return CMD_FAIL;
        }
        if (incIOaddress) slotAddress++;
    }
    return CMD_OK;
}

// Slot Check                  	SCHK	cmd_slotCassetteCheck	SCHK                                            	戻値: SLT1/2の接続状態 +OK    	SlotのCassette接続状態を表示(Power ON不要)
int cmd_slotCassetteCheck(const Command_t* cmd) {
    uint32_t data;
//-Rev B
//    data = ((gpioc_lo_in_get() & 0x00000030) >> 4); // GPIO の該当ビットを抽出

#if HWINFO_SLOTNUM==1 
//Rev B2-
    data = ((gpioc_lo_in_get() & 0x00000020) >> 5); // GPIO の該当ビットを抽出
    if (data == 1) cdc_printf("0000\n");
    if (data == 0) cdc_printf("0010\n");
#endif

#if HWINFO_SLOTNUM==2 
//Rev B2-
    data = ((gpioc_lo_in_get() & 0x00000020) >> 5); // GPIO の該当ビットを抽出
    if (data == 3) cdc_printf("0000\n"); // 接続状態パターン出力
    if (data == 2) cdc_printf("0010\n");
    if (data == 1) cdc_printf("0100\n");
    if (data == 0) cdc_printf("0110\n");
#endif


    return CMD_OK;
}

// BUFFER Send Host            	BSND	cmd_buf2Host        	BSND,[Buffer Address],[Length]                  	戻値: CSUM(ASCII) + OK        	Buffer RAMへのHOSTからのデータ転送
int cmd_buf2Host(const Command_t* cmd) {
    int startAddress;
    int length;
    
    // パラメータ
    if (cmd->arg_val[0] == -1)  startAddress = 0; // デフォルト 0
    else                        startAddress = cmd->arg_val[0];
    if (startAddress > DATABUF_SIZE) return CMD_FAIL; // 範囲超えは失敗

    if (cmd->arg_val[1] == -1)  length = DATABUF_SIZE; // デフォルト全域
    else                        length = cmd->arg_val[1];

    if (startAddress + length > DATABUF_SIZE)  return CMD_FAIL; // 範囲チェック
//    printf("cmd_buf2Host\n");                   // デバッグ
    cdc_bufOutput(startAddress,length);         // 実データを CDC キューへ積む
    return CMD_OK;
}

// BUFFER Receive Host         	BRCV	cmd_host2buf        	BRCV,[Buffer Address],[Length]                  	戻値: CSUM(ASCII) + OK        	Buffer RAMからHOSTへのデータ転送
int cmd_host2buf(const Command_t* cmd) {
    // メインの処理はCPU0で行われるのでこっちはPASS/FAILのみ判定している
    if (cmd->arg_val[1] != 0)  return CMD_FAIL;
    return CMD_OK;
}

// Move2Boot Mode    	_FFU	cmd_ffuMode        	FFUON            	戻値: 無し       	Bootloaderを起動します。
int cmd_ffuMode(const Command_t* cmd) {
    cdc_printf("Move to Boot mode after 3Sec.\nBye...\n"); // 通知
    busy_wait_ms(3000);                                       // 3秒待機
    reset_usb_boot(REBOOT2_FLAG_REBOOT_TYPE_NORMAL ,0);       // Bootloader 起動
    return CMD_OK;
}

// IO Write                    	IOWR	cmd_ioWrite         	IOWR,[IO],[Data]                                	戻値: OK                      	IOから1Byte Writeします
int cmd_ioWrite(const Command_t* cmd) {
    uint16_t address;
    uint8_t data;

    if (!z80AddressVaild(cmd->arg_val[0]))  return CMD_FAIL; // IO 番号チェック
    address = (uint16_t)cmd->arg_val[0];

    if (cmd->arg_val[1] < 0 || cmd->arg_val[1] > 0xff) return CMD_FAIL; // Issue #11: byte範囲外の書込みを拒否
    data = (uint8_t) cmd->arg_val[1];

    if (displayFlag == true) cdc_printf("%04x : %02x\n",address,data);               // デバッグ出力
    if (slotWriteIO(address, data) != CMD_OK) return CMD_FAIL; // 実 IO 書き込み
    return CMD_OK;
}

// IO Read                     	IORD	cmd_ioRead          	IORD,[IO]                                       	戻値: Read値 + OK             	IOへ1Byte Readします
int cmd_ioRead(const Command_t* cmd) {
    uint16_t address;
    uint8_t data;

    if (!z80AddressVaild(cmd->arg_val[0]))  return CMD_FAIL; // IO 番号チェック
    address = (uint16_t)cmd->arg_val[0];

    if (slotReadIO(address, &data) != CMD_OK) return CMD_FAIL; // 実 IO 読み出し
    cdc_printf("%04x : %02x\n",address,data);                   // 出力
    return CMD_OK;
}

// シリアルデバッグコードの表示
int cmd_setdebuglog(const Command_t* cmd) {
    comdbgFlag = true;
    return CMD_OK;
}
// DISPON　CMD後のOK表示無し
int cmd_err_displayOff(const Command_t* cmd) {
    passCount = 0;                         // カウントリセット
    errCount = 0;
    displayFlag = false;                   // 表示OFF
    return CMD_OK;
}

// DISPON　CMD後のOK表示無し
int cmd_err_displayOn(const Command_t* cmd) {
    cdc_printf("PASS : %d\n",passCount);   // PASS 表示
    cdc_printf("FAIL : %d\n",errCount);    // FAIL 表示
    passCount = 0;                         // カウントリセット
    displayFlag = true;                    // 表示 ON
    if (errCount != 0){
        errCount = 0;
        return CMD_FAIL;                   // エラーがあれば FAIL
    }

    errCount = 0;
    return CMD_OK;
}

// Slot Mem Read make Hash     	SMTH	cmd_slotReadTransfer	SMTR,[Address](,[Length],[Buffer Address],[Slot])	戻値: なし                    	SlotからBufferへ一括Readします
int cmd_slotReadTransferWithHash(const Command_t* cmd) {
    int bufAddress;
    uint16_t slotAddress;
    int length;
    int i;
    uint8_t slot;
    uint8_t data;
    int hash = 0x5381;

    // パラメータ
    if (!z80AddressVaild(cmd->arg_val[0]))  {
        return CMD_FAIL;
    }
    slotAddress = (uint16_t)cmd->arg_val[0]; // スロット側の開始アドレス

    if (cmd->arg_val[1] == -1)  length = DATABUF_SIZE; // length デフォルト
    else                        length = cmd->arg_val[1];

    if (cmd->arg_val[2] == -1)  bufAddress = 0;        // バッファ先頭デフォルト
    else                        bufAddress = cmd->arg_val[2];

    if (cmd->arg_val[2] >= DATABUF_SIZE) {
        return CMD_FAIL;
    }
    if (bufAddress + length >= DATABUF_SIZE)  length = DATABUF_SIZE - bufAddress; // 範囲補正

    slot = slotVaild(cmd->arg_val[3]);                    // スロット判定
    if (slot == 0) {
        return CMD_FAIL;
    }
    
    for (i = bufAddress ; i < (bufAddress + length) ; i++){
        if (slotReadData(slot, slotAddress, &data) != CMD_OK) { // 1バイト読んで
            return CMD_FAIL;
        }
//        if (i==0) printf ("SM0:%02x %d,%04X",data,slot,slotAddress);    //debugd
//        if (i==1) printf ("SM1:%02x %d,%04X",data,slot,slotAddress);    //debugd
        slotMem[i] = data;                     // バッファへ格納
        hash = ((hash << 5) + hash) ^ data;
        slotAddress++;                         // スロット側アドレスインクリメント
    }
    cdc_printf("%04x : %08x\n",length,hash);   // データサイズとHash値出力
    return CMD_OK;
}
// RMSET,[Mapper Selecter Address],[Bank Address],[Bank size]   (追加 V1.40～) Mega ROM Mapperの設定
int cmd_romMapperSet(const Command_t* cmd) {

    if (cmd->arg_val[2] == 0) return CMD_FAIL;    // Issue #13: 0バイトのバンク設定を拒否

    if (!z80AddressVaild(cmd->arg_val[0]))  {
        return CMD_FAIL;
    }
    romMapper.mapSelAddress = (uint16_t)cmd->arg_val[0];
    if (romMapper.mapSelAddress != 0xffff) romMapper.megarom = true;
    else  romMapper.megarom = false;

   if (!z80AddressVaild(cmd->arg_val[1]))  {
        return CMD_FAIL;
    }
    romMapper.romReadAddress = (uint16_t)cmd->arg_val[1];
 
  if (!z80AddressVaild(cmd->arg_val[2]))  {
        return CMD_FAIL;
    }
    romMapper.romReadSize = (uint16_t)cmd->arg_val[2];
 
    return CMD_OK;

}

// RMRD,[Mapper Start],[Mapper End](,[Slot])                    (追加 V1.40～) Mega ROMの一括Read
int cmd_romMapperRead(const Command_t* cmd) {

    int bankStart,Banklength;                       // Issue #4: 終端100hでバンク番号を巻き戻さない
    uint8_t slot;
    int bank;
    uint8_t readData;
    uint16_t address;

    int length = 0;
    bool cmdResult;
        
    if (cmd->arg_val[0] == -1)  return CMD_FAIL;            // データ必須
    bankStart = cmd->arg_val[0];
    if (bankStart < 0 || bankStart > 0xff) return CMD_FAIL;

    if (cmd->arg_val[1] == -1)  return CMD_FAIL;            // データ必須
    Banklength = cmd->arg_val[1];
    if (Banklength < 0 || Banklength > 0x100 - bankStart) return CMD_FAIL;

    slot = slotVaild(cmd->arg_val[2]);
    if (slot == 0) return CMD_FAIL;                         // スロット不正

    cmdResult = CMD_OK;                             // レビュー#9: Issue #10修正で未使用となったtotalLengthを削除

    for (bank = bankStart;bank < (bankStart+Banklength);bank++){
        address = romMapper.romReadAddress;
        if (romMapper.megarom) {
            slotWriteData(slot, romMapper.mapSelAddress, bank);
        }

        length = 0;
        while(length < (int) romMapper.romReadSize){
            int remain = (int)romMapper.romReadSize - length; // Issue #10: バンク内の残量で分割
            int chunk = (remain < CDC_PRINTF_BUF_SIZE) ? remain : CDC_PRINTF_BUF_SIZE;
            int index = cdc_queue_reserve();

            for (int i=0;i<chunk;i++){

                if (cmdResult == CMD_OK) {
                    cmdResult = slotReadData(slot, address, &readData);
                    if (cmdResult != CMD_OK) readData = 0x00;
                }
                cdc_tx.queue[index].buf[i] = readData;
                address++;
            }

            cdc_queue_publish(index, chunk);
            length += chunk;                           // オフセット進める
        }
    }
    return cmdResult;

}

void ledColorInit(void){
    ledColorR[LED_STATUS_IDLE] =   0x0; ledColorG[LED_STATUS_IDLE] =   0x0; ledColorB[LED_STATUS_IDLE] =   0x0;
    ledColorR[LED_STATUS_READY] =  0x0; ledColorG[LED_STATUS_READY] =  0x0; ledColorB[LED_STATUS_READY] =  0x0;
    ledColorR[LED_STATUS_PON] =    0x7; ledColorG[LED_STATUS_PON] =   0x40; ledColorB[LED_STATUS_PON] =    0x7;
    ledColorR[LED_STATUS_ACC] =   0x40; ledColorG[LED_STATUS_ACC] =    0x7; ledColorB[LED_STATUS_ACC] =    0x7;
}


int cmd_ledColorReady(const Command_t* cmd) {

    if (cmd->arg_val[0] == -1)  ledColorR[LED_STATUS_READY] = 0x10;
    else                        ledColorR[LED_STATUS_READY] = (uint8_t) cmd->arg_val[0];
    if (cmd->arg_val[1] == -1)  ledColorG[LED_STATUS_READY] = 0x10;
    else                        ledColorG[LED_STATUS_READY] = (uint8_t) cmd->arg_val[1];
    if (cmd->arg_val[2] == -1)  ledColorB[LED_STATUS_READY] = 0x10;
    else                        ledColorB[LED_STATUS_READY] = (uint8_t) cmd->arg_val[2];
    ledTask(true);
    return CMD_OK;
}

int cmd_ledColorPowerOn(const Command_t* cmd) {

    if (cmd->arg_val[0] == -1)  ledColorR[LED_STATUS_PON] = 0x07;
    else                        ledColorR[LED_STATUS_PON] = (uint8_t) cmd->arg_val[0];
    if (cmd->arg_val[1] == -1)  ledColorG[LED_STATUS_PON] = 0x40;
    else                        ledColorG[LED_STATUS_PON] = (uint8_t) cmd->arg_val[1];
    if (cmd->arg_val[2] == -1)  ledColorB[LED_STATUS_PON] = 0x07;
    else                        ledColorB[LED_STATUS_PON] = (uint8_t) cmd->arg_val[2];
    ledTask(true);
    return CMD_OK;
}

int cmd_ledColorAcc(const Command_t* cmd) {

    if (cmd->arg_val[0] == -1)  ledColorR[LED_STATUS_ACC] = 0x40;
    else                        ledColorR[LED_STATUS_ACC] = (uint8_t) cmd->arg_val[0];
    if (cmd->arg_val[1] == -1)  ledColorG[LED_STATUS_ACC] = 0x07;
    else                        ledColorG[LED_STATUS_ACC] = (uint8_t) cmd->arg_val[1];
    if (cmd->arg_val[2] == -1)  ledColorB[LED_STATUS_ACC] = 0x07;
    else                        ledColorB[LED_STATUS_ACC] = (uint8_t) cmd->arg_val[2];
    ledTask(true);
    return CMD_OK;
}



// ---- Core1 コマンド実行ループ ----
void core1_entry(); // commands.c のテーブルを使うので先に宣言 (実体は下の core1_entry 実装が使う)

void core1_entry() {
    while (true) {
        MGA_MARK(mga_core1_stage = 1);
        if (count > 0) {
            // バッファからコマンド取り出し
            if(commandBufs[read_idx].valid) {
                bool dispatched = false;
                for (size_t i=0; i<cmd_table_size; ++i) { // commands.c で定義されたテーブルを参照
                    if (strcmp((const char *)commandBufs[read_idx].cmd, cmd_table[i].name)==0) { // コマンド名比較
                        MGA_MARK(mga_core1_stage = 2);
                        int cmd_err = cmd_table[i].func((const Command_t *)&commandBufs[read_idx]); // 実行
                        MGA_MARK(mga_core1_stage = 3);
                        if (displayFlag){
//                          printf("C:%s R:%d %02x %02x\n",commandBufs[read_idx].cmd,cmd_err,slotMem[0],slotMem[1]); //debugd
                            if (cmd_err == CMD_OK)  cdc_printf("OK\n"); // 成功表示
                            else if (cmd_err == CMD_FAIL) cdc_printf("FAIL\n"); // 失敗表示
                            else if (cmd_err == CMD_BADPARM) cdc_printf("Bad Parameter\n"); // bad param
                            else if (cmd_err == CMD_UNKNOW) cdc_printf("Unknow Error\n"); // unknown
                        }else{
                            if (cmd_err == CMD_OK)  passCount++; // 表示OFF時はカウントのみ
                            else errCount++;
                        }
                        dispatched = true;
                        break;
                    }
                }
                if(!dispatched)
                    cdc_printf("Unknown command: [%s]\n", commandBufs[read_idx].cmd); // 未登録コマンド
            }
            MGA_MARK(mga_core1_stage = 4);
            mutex_enter_spin(&cmdcount_mutex);
            if (cmdUsesBuf[read_idx]) {                 // 夜間試験3-5/レビュー#4: Buffer使用コマンドの完了
                cmdUsesBuf[read_idx] = false;
                bufCmdPending--;
            }
            commandBufs[read_idx].valid = false;        // 使用済みにする
            read_idx = (read_idx + 1) % CMD_BUF_NUM;    // 次の読み出し位置へ
            count--;                                    // 件数デクリメント
            mutex_exit(&cmdcount_mutex);
        } else {
//            sleep_ms(1); // 無処理時待機
        }
    }
}

// ---- Core0 (USB受信&パース&キュー保存) ----
int main(void)
{

    // Initialize TinyUSB stack
    board_init();                                   // board 初期化

    // mutex_init(&usb_task_mutex);                 // mutex 初期化
    // gpio_init(LED_PIN); gpio_set_dir(LED_PIN, GPIO_OUT);
    // gpio_init(MOTOR_PIN); gpio_set_dir(MOTOR_PIN, GPIO_OUT);

    // let pico sdk use the first cdc interface for std io
    stdio_init_all();                                // stdio を USB CDC にルーティング (可能なら)

    init_all_pins();                                 // GPIO を全初期化 (ports.c の配列を使用)

    pio_gpio_init(pio, CLOCK_PIN);
    gpio_disable_pulls(CLOCK_PIN);


    // PIOプログラムをロード
    if (pcbRevF) {
        uint clkoffset = pio_add_program(pio, &pwm_push_pull_program);
        pwm_push_pull_program_init(pio, sm_slotclk, clkoffset, CLOCK_PIN);
    } else {
        uint clkoffset = pio_add_program(pio, &pwm_low_hiz_program);
        pwm_low_hiz_program_init(pio, sm_slotclk, clkoffset, CLOCK_PIN);
    }

//    SlotPowerON();

    uint offset = pio_add_program(pio, &ws2812_program); // PIO プログラムを追加
    ws2812_program_init(pio, sm_ws2812, offset, WS2812_PIN, 800000, IS_RGBW); // WS2812 初期化
//   ws2812_program_init(pio0, 0, offset, WS2812_PIN, 800000, IS_RGBW); // WS2812 初期化

    tusb_init();                                     // TinyUSB スタック初期化

    // TinyUSB board init callback after init
    if (board_init_after_tusb) {
        board_init_after_tusb();                     // ボード固有の後処理呼び出し (存在する場合)
    }

    // コマンドバッファ初期化
    for(int i=0;i<CMD_BUF_NUM;i++) commandBufs[i].valid = false; // 全エントリ無効化
    write_idx = 0;                                    // 索引初期化
    read_idx = 0;
    count = 0;
    ledColorInit();                                    //LED Color Table初期化

    multicore_launch_core1(core1_entry);              // Core1 にコマンド処理ループを起動
//    enable_clock();

    printf("\nMSXPlayer Game Card Adapter for RP2350\nCopyright @v9938\n"); // 起動画面
    printf("Release Data: %s\n\n",__DATE__);

    printf("Ready to Command\n");                     // 準備完了表示
    // main run loop
    while (1) {
        // TinyUSB device task | must be called regurlarly
        MGA_MARK(mga_core0_stage = 1);
        tud_task();                                   // TinyUSB の定期処理 (USB イベント処理)
       
        // cdc tasks
        MGA_MARK(mga_core0_stage = 2);
        cdc_task();                                   // CDC キュー送受信処理
        MGA_MARK(mga_core0_stage = 3);
        ledTask(false);                                    // LED 更新
        MGA_MARK(mga_usb_loops++);
    }

    // indicate no error
    return 0;
}

void cdc_task(void)
{
    MGA_MARK(mga_core0_stage = 20);
//  if (tud_cdc_connected()){                         // CDC 接続されているか
  if (tud_ready()){                         // CDC 接続されているか(DTS無し対策)
        MGA_MARK(mga_core0_stage = 21);
        brcv_timeout_task();                          // 夜間試験3-10: BRCV本体の途切れタイムアウト監視
//        printf("tud_ready\n");
        //受信TASK
        if (tud_cdc_available() || rxPos < rxLen) {   // 受信データ(または保留中の受信データ)があるか
            tud_cdc_rx_cb(0);                         // 受信コールバック処理 (read とパースを行う)
        }else{
//            sleep_ms(1);                              // 無ければ少し待つ
        }
    }else{
//         printf("Not Ready\n");
    }

    // 送信TASK
    // CDC出力バッファから実際にUSBに出力
    MGA_MARK(mga_core0_stage = 22);
    if (tud_ready() && tud_cdc_n_ready(0)) {
        MGA_MARK(mga_core0_stage = 23);
        int tx_index = -1;
        size_t tx_offset = 0;
        size_t tx_remain = 0;
        // Issue #15: Core0 must keep servicing USB while Core1 owns the TX metadata.
        if (!mutex_try_enter(&cdc_output_mutex, NULL)) return;
        MGA_MARK(mga_core0_stage = 24);
        if (!cdc_tx.active && cdc_tx.count > 0 && cdc_tx.queue[cdc_tx.read_index].state == CDC_MSG_READY) {
            cdc_tx.length = (cdc_tx.queue[cdc_tx.read_index].binLength == 0) ?
                            strlen(cdc_tx.queue[cdc_tx.read_index].buf) :
                            cdc_tx.queue[cdc_tx.read_index].binLength;
            cdc_tx.offset = 0;
            cdc_tx.active = true;
            cdc_tx.queue[cdc_tx.read_index].state = CDC_MSG_SENDING;
        }
        if (cdc_tx.active) {
            tx_index = cdc_tx.read_index;
            tx_offset = cdc_tx.offset;
            tx_remain = cdc_tx.length - cdc_tx.offset;
        }
        mutex_exit(&cdc_output_mutex);
        MGA_MARK(mga_core0_stage = 25);

        if (tx_index >= 0) {
            uint32_t available = tud_cdc_n_write_available(0);
            MGA_MARK(mga_core0_stage = 26);
            uint32_t write_len = (available < tx_remain) ? available : (uint32_t)tx_remain;
            uint32_t written = 0;
            if (write_len > 0) written = tud_cdc_write(&cdc_tx.queue[tx_index].buf[tx_offset], write_len);
            MGA_MARK(mga_core0_stage = 27);

            mutex_enter_spin(&cdc_output_mutex);
            MGA_MARK(mga_core0_stage = 28);
            if (cdc_tx.active && cdc_tx.read_index == tx_index &&
                cdc_tx.queue[tx_index].state == CDC_MSG_SENDING) {
                cdc_tx.offset += written;
            }
            if (cdc_tx.active && cdc_tx.offset == cdc_tx.length) {
                tud_cdc_write_flush();               // キュー1件の末尾でのみflush
                MGA_MARK(mga_core0_stage = 29);
                cdc_tx.queue[cdc_tx.read_index].state = CDC_MSG_FREE;
                cdc_tx.read_index = (cdc_tx.read_index + 1) % CDC_PRINTF_QSIZE;
                cdc_tx.count--;
                cdc_tx.active = false;
                cdc_tx.length = 0;
                cdc_tx.offset = 0;
            }
            mutex_exit(&cdc_output_mutex);
            MGA_MARK(mga_core0_stage = 30);
        }
    }

}

// callback when data is received on a CDC interface

// 夜間試験3-10: 受付済みBRCV(write_idxに解析済み)をキューへ登録する。remain=0でOK、0以外でCore1がFAILを返す
// (正常完了とタイムアウト中断で共通。BRCVの受付時点でキューの空きは確認済み)
static void brcv_enqueue_result(int remain) {
    mutex_enter_spin(&cmdcount_mutex);
    cmdUsesBuf[write_idx] = false;                     // BRCV本体はCore0で書込み済み(Core1はOK/FAIL判定のみ)
    commandBufs[write_idx].arg_val[1] = remain;
    commandBufs[write_idx].valid = true;               // 受信完了 => コマンドを有効化
    write_idx = (write_idx + 1) % CMD_BUF_NUM;         // 次の書き込み位置へ
    count++;                                           // キュー件数インクリメント
    mutex_exit(&cmdcount_mutex);
}

// 夜間試験3-7: 改行コードの学習状態を初期化する (接続状態変化・BRCV中断で共通)
static void eol_learning_reset(void) {
    eolKnown = false;
    eolAfterLine = false;
    eolTwo = false;
    eolFirst = 0;
    eolLast = 0;
}

// 夜間試験3-10: BRCV本体受信の中断。受信途中の状態・行バッファ・未処理の受信データを破棄する
// reportFail=true のときは保留中のBRCVを残量付きでキューへ登録し、Core1の cmd_host2buf() に FAIL を返させる
// (Core0のコールバック/タスクからのみ呼ぶ。送信キューは破棄しない)
static void brcv_abort(bool reportFail) {
    if (brcvActive && reportFail) {
        brcv_enqueue_result(brcvRemain);              // 0以外 => FAIL
    }
    brcvActive = false;
    brcvRemain = 0;
    brcvPendingEol = 0;
    lineLen = 0;
    lineOverflow = false;
    eol_learning_reset();
    rxPos = rxLen;                                    // 読出し済みで未処理の受信データを破棄
    tud_cdc_read_flush();                             // TinyUSB受信FIFOに残るデータを破棄
}

// 夜間試験3-10: BRCV本体の途切れタイムアウト監視 (cdc_task から毎ループ呼ぶ)
static void brcv_timeout_task(void) {
    if (brcvTimeoutMs == 0) return;                   // HSET,4,0 で無効(従来動作)
    if (!brcvActive && !brcvDiscard) return;          // レビュー#5: 監視対象が無いときはタイマーを読まない
    uint32_t now = time_us_32();
    if ((now - brcvLastRxUs) <= brcvTimeoutMs * 1000u) return;
    if (brcvActive) {
        brcv_abort(true);                             // 途切れ => FAIL を返して中断
        brcvDiscard = true;                           // 遅れて届く本体の残りをコマンドとして実行しない
        brcvLastRxUs = now;
    } else if (brcvDiscard) {
        brcvDiscard = false;                          // 設定時間の無通信を確認 => 通常受信へ復帰
    }
}

void tud_cdc_line_state_cb(uint8_t itf, bool dtr, bool rts)
{
    printf("Set CDC Parameter...\n");
    displayFlag = true;
    crlfFlag = false;         // CR/LF 判定フラグ (BRCV 用)
    eol_learning_reset();     // 夜間試験3-7: 接続先が変わった可能性があるため改行学習をやり直す
    if (!dtr && (brcvActive || brcvDiscard)) {        // 夜間試験3-10: ポートclose(DTR OFF)でBRCV受信を中断
        brcv_abort(false);
        brcvDiscard = false;
    }

}

void tud_umount_cb(void) {
    cdc_queue_reset();        // USB切断時は未送信データと送信中状態を破棄
    brcv_abort(false);        // 夜間試験3-10: USB切断でBRCV受信を中断
    brcvDiscard = false;
}

void tud_cdc_send_break_cb(uint8_t itf, uint16_t wValue) {

    //Break信号が来た場合はCDC Queを空にします。
    printf("Breaked CDC...\n");
    displayFlag = true;
    cdc_queue_reset();
    brcv_abort(false);        // 夜間試験3-10: BREAKでBRCV受信を中断
    brcvDiscard = false;

}


// 夜間試験3-5: Bufferを使うコマンドか (BRCVの書込み順序保証用)。キュー登録時に1回だけ判定する
static bool cmd_name_uses_buffer(const char *name) {
    static const char *const bufCmds[] = {"BSND", "BSCR", "SMTR", "SMTW", "SMTH", "IOTR", "IOTW", "BCLR", "BDMP"};
    for (size_t j = 0; j < sizeof(bufCmds) / sizeof(bufCmds[0]); j++) {
        if (strcmp(name, bufCmds[j]) == 0) return true;
    }
    return false;
}

// 夜間試験3-5: 実行中/待機中のBuffer使用コマンドがあるか。レビュー#4: 件数カウンタでO(1)判定
static inline bool cmd_queue_uses_buffer(void) {
    return bufCmdPending > 0;
}

void tud_cdc_rx_cb(uint8_t itf)
{
    MGA_MARK(mga_rx_callbacks++);
    MGA_MARK(mga_core0_stage = 10);
    // 夜間試験3-10: BRCV受信状態は brcv_abort() で中断できるよう関数外(brcvAddress/brcvRemain/brcvActive/brcvPendingEol)へ移動
    #define startAddress   brcvAddress
    #define length         brcvRemain
    #define bcvCmd         brcvActive
    #define pendingLineEnd brcvPendingEol
    static bool bcvFail = false;                      // BRCV チェック失敗フラグ
    uint32_t len;
    if (rxPos >= rxLen) {
        rxLen = tud_cdc_read(rx_buf, RX_BUF_SIZE-1);  // CDC からデータ読み出し
        rxPos = 0;
        if (rxLen > 0) brcvLastRxUs = time_us_32();   // 夜間試験3-10: 途切れタイムアウト判定用の最終受信時刻
    }
    if (brcvDiscard) {                                // 夜間試験3-10: タイムアウト後の遅着データは実行せず破棄
        rxPos = rxLen;
        return;
    }
    len = rxLen;
    MGA_MARK(mga_core0_stage = 11);
    char c;

    for (uint32_t i = rxPos; i < len; ++i) {
        rxPos = i + 1;

        if (bcvCmd == true){
            if (pendingLineEnd != 0) {
                char expected = pendingLineEnd;
                pendingLineEnd = 0;
                if (rx_buf[i] == (uint8_t)expected) continue;
            }
            uint32_t copy_len = len - i;
            if (copy_len > (uint32_t)length) copy_len = (uint32_t)length;
            memcpy(&slotMem[startAddress], &rx_buf[i], copy_len);
            startAddress += copy_len;
            length -= copy_len;
            i += copy_len - 1;
            rxPos = i + 1;
            if (length==0){
                brcv_enqueue_result(0);                 // 受信完了 => コマンドを有効化 (レビュー#8: 中断時と共通化)
                bcvCmd = false;                         // BRCV モード終了
#ifdef BIN_DEBUG
                if (comdbgFlag)
                    printf("BIN End\n");       // デバッグ表示
#endif
            }
        }else{

            char c = toupper(rx_buf[i]);                   // 受信文字を大文字化 (コマンドは大文字前提)
#ifdef BIN_DEBUG
            if (comdbgFlag)
            //for Debug
                printf("%c",c);                            // 受信文字をデバッグ出力
#endif
 
            // 改行トリガー
            if ((uint8_t)c == ASCII_LF || (uint8_t)c == ASCII_CR) {
                
                if (lineLen == 0) crlfFlag = true;      // このFlagが立つ場合は改行は2Byte (CRLF 対策)
                if (lineLen == 0 && eolAfterLine) {
                    if ((uint8_t)c != eolLast) {        // CRLF/LFCRの組なら2文字改行と学習
                        eolKnown = true; eolTwo = true; eolFirst = eolLast;
                    } else {                            // レビュー#2: 同じ改行文字の連続は空行(1文字改行)と学習
                        eolKnown = true; eolTwo = false; eolFirst = eolLast;
                    }
                }
                eolAfterLine = (lineLen > 0);           // 行末の1文字目
                eolLast = (uint8_t)c;

                if (lineLen > 0) {                      // 行バッファに何か入っていればパース開始
                    if (count >= CMD_BUF_NUM) {         // 夜間試験3-4: コマンドキュー満杯: 改行位置から次回再開し、USB受信を止める
                        rxPos = i;
                        return;
                    }
                    // 夜間試験3-5: BRCVはCore0で即時にバッファへ書込むため、先行コマンド(Core1)の完了を待って順序を保証する
                    if (count > 0 && lineLen >= 4 && memcmp(lineBuf, "BRCV", 4) == 0 &&
                        (lineLen == 4 || lineBuf[4] == ',') && cmd_queue_uses_buffer()) {
                        rxPos = i;
                        return;
                    }
                    lineBuf[lineLen] = '\0';           // NUL 終端
                    // パースしてキューに格納
                    char tmpCmd[MAX_STRING] = {0};     // 一時 CMD 保持
                    char tmpArg[MAX_STRING] = {0};     // 一時 Arg 保持
                    char tmpData[MAX_STRING] = {0};    // tmpData (元コードの用途に合わせる)
                    int tmp_arg_val[MAX_ARG];          // 第2,3,4,5 の 16 進変換結果

                    for (uint j = 0; j< MAX_ARG;j++){
                        tmp_arg_val[j] = -1;          // 格納BUFFER初期化 // -1 は未指定
                    }

                    int idx=0;
                    char* rest = lineBuf;
                    char* token = strsep(&rest, ",");  // 夜間試験3-3: カンマ区切り (空パラメータも位置を保持)
                    // レビュー#10: strsepは初回にNULLを返さないため、strtok時代の第1パラのみの特例処理は削除

                    while (token && idx<5) {
                        if(idx==0) strncpy(tmpCmd, token, MAX_STRING-1);       // 第1パラはコマンド
                        else       strncpy(tmpArg, token, MAX_STRING-1);       // 第2パラはそのまま保持
        
                        // 第二パラメータがある場合、16進変換 (夜間試験3-3: 第5パラ=arg_val[3]まで)
                        if ((idx >= 1) && (idx <= MAX_ARG) && (strlen(tmpArg) > 0)) {
                            if (!parse_hex_string(tmpArg, &(tmp_arg_val[idx-1]))) {
                                tmp_arg_val[idx-1] = -1; // 変換失敗は -1 を設定
                            }
                        }
                        // 第2パラは文字列としても利用するケースがあるため保持
                        if (idx==1) {
                            strncpy(tmpData, tmpCmd, MAX_STRING-1); // （元コードの意図を保つ）
                        }
                        token = strsep(&rest, ","); // 次トークン
                        idx++;
                    }
                    
                    // 空パラメータも含めバッファに入れる
                    if(count<CMD_BUF_NUM) {                   // キューに空きがあるかチェック
                        strncpy((char*)commandBufs[write_idx].cmd, tmpCmd, MAX_STRING-1); // コマンド文字列コピー
                        strncpy((char*)commandBufs[write_idx].arg, tmpData, MAX_STRING-1); // arg コピー

                        for (uint j = 0; j< MAX_ARG;j++){
                                commandBufs[write_idx].arg_val[j]  =  tmp_arg_val[j]; // arg 値コピー
                        }

                        // BRCVのみCore0で処理するのでこの場で判定しておく
                        if (strcmp((const char *)commandBufs[write_idx].cmd,"BRCV")==0) {
                            bcvFail = false;
#ifdef BIN_DEBUG
                            if (comdbgFlag)
                                printf("BRCV_OK\n");               // デバッグ
#endif
                                // BRCVパラメータチェック
                            if (commandBufs[write_idx].arg_val[0] == -1)  startAddress = 0; // デフォルトアドレス
                            else startAddress = commandBufs[write_idx].arg_val[0];
                            if (startAddress >= DATABUF_SIZE) bcvFail = true; // 範囲チェック

                            if (commandBufs[write_idx].arg_val[1] == -1)  length = DATABUF_SIZE; // デフォルト長
                            else  length = commandBufs[write_idx].arg_val[1];
                            if (length >= DATABUF_SIZE) length = DATABUF_SIZE; // 制限

                            if (startAddress + length > DATABUF_SIZE)  bcvFail = true; // Issue #5: 末尾ちょうどの転送を許可
                            if (bcvFail == false && length > 0) { // 夜間試験3-6: 長さ0は本体待ちをせず即完了
                                bcvCmd = true;                   // BRCV 受信モードに移行
                                brcvLastRxUs = time_us_32();     // 夜間試験3-10: 途切れ判定は本体受信開始から計る
                                uint8_t opposite = ((uint8_t)c == ASCII_CR) ? ASCII_LF : ASCII_CR;
                                bool eolSingle = eolKnown && (eolTwo ? ((uint8_t)c != eolFirst) : ((uint8_t)c == eolFirst));
                                if (eolSingle) {
                                    // 学習済みの改行が1文字: 次のバイトは本体として扱う
                                } else if (((i + 1) < len) && (rx_buf[i + 1] == opposite)) {
                                    i++;                         // 同一受信内のCRLF/LFCRを即時除外
                                    rxPos = i + 1;
                                    crlfFlag = true;
                                } else if (crlfFlag || (!eolKnown && (uint8_t)c == ASCII_CR)) {
                                    // 受信境界をまたぐ2文字目だけ保留 (次バイトが一致した時だけ捨てる)
                                    // レビュー#6: 改行未学習の初回コマンドがCRで終わった場合もCRLFの可能性があるためLFを保留
                                    pendingLineEnd = opposite;
                                }
                                eolAfterLine = false;            // BRCV行の改行処理は完了(本体を改行学習に使わない)
                            } 
                        }else{
                            bcvCmd = false;                     // BRCV 以外は通常キュー登録
                        }
                        if (bcvCmd == false){
                            
                            mutex_enter_spin(&cmdcount_mutex);
                            cmdUsesBuf[write_idx] = cmd_name_uses_buffer(tmpCmd);   // レビュー#4: 登録時に1回だけ判定
                            if (cmdUsesBuf[write_idx]) bufCmdPending++;
                            commandBufs[write_idx].valid = true; // キューエントリを有効化
                            write_idx = (write_idx + 1) % CMD_BUF_NUM; // 書き込みインデックス更新
                            count++;                              // 件数インクリメント
                            mutex_exit(&cmdcount_mutex);

                        }
                    } else {
                        cdc_printf("Buffer full! Dropped: %s\r\n", lineBuf); // キュー満杯時の通知
                    }
                    lineLen = 0; // 行バッファクリア
                }
                lineOverflow = false;                   // 溢れた行は改行で破棄完了
            } else if (lineOverflow) {
                // 夜間試験3-8: 溢れた行の残りは改行まで破棄 (後半を別コマンドとして実行しない)
            } else {
                if (eolAfterLine) {                     // 1文字改行の直後に通常文字: 1文字改行と学習
                    eolKnown = true; eolTwo = false; eolFirst = eolLast;
                    eolAfterLine = false;
                }
                if (lineLen < LINE_BUF_SIZE-1) {
                    lineBuf[lineLen++] = c;            // 行バッファへ追加
                } else {
                    // オーバーフロー時はlineバッファクリア
                    lineLen = 0;                        // バッファ溢れ検出 -> クリア
                    lineOverflow = true;
                }
            }
        }
    }
    rxPos = len;                                        // 受信データをすべて処理済み
    #undef startAddress
    #undef length
    #undef bcvCmd
    #undef pendingLineEnd
}
