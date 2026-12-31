# USB-MIDI Adapter ソースレビュー依頼資料

## 依頼内容

PC側ではUSB-MIDIデバイスと6ポートが認識される一方、CDC診断ログが表示されず、SC-8850へのMIDI中継も確認できていません。CDCの送受信、TinyUSBタスクの実行、Host側列挙、診断ログの保持・出力経路をコードからレビューしてください。

特に、現行ファームウェアで `CDC diagnostic ready` が出ない理由と、PC側のCDCエコー／下流USB Hostの状態を分けて判断する方法を確認してください。推測とコードまたは観測で確認できる事実を区別し、再現可能な確認方法と必要な修正案を示してください。

## リポジトリ状態

- リポジトリ: `pico_midi_adapter`
- ブランチ: `feature_make_adapter`
- HEAD: `631396a Retain MIDI packets during downstream routing races`
- 現在の未コミット差分: `main.c` のCDC/Host診断変更、`tusb_config.h` の列挙バッファ拡大、READMEと本資料の更新
- RP2350ファームウェアビルド: 成功
- ネイティブUT: 5件成功
- 実機でSC-8850列挙・MIDIインターフェースopen・MIDIデータ転送・音出しを確認

最新の作業ツリーでビルドした成果物:

- ELF: `build-rp2350/pico_midi_adapter.elf`（SC-8850 vendor-specific interface対応入り）
- UF2: `build-rp2350/pico_midi_adapter.uf2`（2026-12-31 10:36生成、122368 bytes）

実機では10:36版でSC-8850の列挙、Interface 2、6/6 cables、MIDI転送と音出しを確認済みです。

## 現在の構成

- 基板ターゲット: `waveshare_rp2350_usb_a` / RP2350
- Pico SDK 2.2.0、SDK同梱TinyUSB 0.18.0
- Type-C側: TinyUSB Device、CDCとUSB-MIDIを公開
- Type-A側: PIO-USB Host、D+ GPIO12、D- GPIO13
- PC側MIDI Descriptor: 固定6ケーブル
- Host側: MIDI Streaming interface 1つ、Bulk IN/OUT各1本を処理
- SC-8850: VID/PID `0582:0003`、Interface 2、6ケーブルの固定プロファイル
- UM-1: VID/PID `0582:0009`、Interface 2、1ケーブルの固定プロファイル。値は公開Linux実装に基づき、実機未確認
- OLED: 未搭載。現行ファームウェアにOLED依存コードはない

## Windows/RLoginでの観測

1. デバイスマネージャーの「サウンド、ビデオ、およびゲーム コントローラー」に `USB MIDI Probe` が表示される。
2. MIDI Mapperに6ポート分が表示される。名前は `USB MIDI Probe` および `MIDI0UT...` 系で、SC-8850固有名表示ではない。
3. COM4のハードウェアIDは以下。これはアダプターのUSB VID/PIDとCDC interface 0に一致する。

   ```text
   USB\VID_CAFE&PID_4067&REV_0100&MI_00
   USB\VID_CAFE&PID_4067&MI_00
   ```

4. RLoginはCOM4、プロトコル `com`、115200/8/NOP/1/NOC、DTR `ALWAYS ON`。
5. RLoginに周期CDC状態ログが表示され、`s`コマンド応答も実装済み。
6. 10:36版でSC-8850（0582:0003）のUSB列挙とMIDI interface openを確認した。

   ```text
   PIO-USB mounted 0582:0003
   MIDI if=2 cables=6/6 IN=... OUT=...
   ```

7. ユーザー報告でMIDIデータ転送とSC-8850の音出しを確認済み。MIDI Mapperのポート表示だけでなく、Type-A側を含む基本経路が動作した。

## 追加で確認されたType-A側の状態

2026-12-31 09:46版では、SC-8850の抜き差しに関係なく次の値が続くと報告された。

```text
hcd_attach=1 hcd_remove=0 mount=0 umount=0 mounted=0 host=none
```

`hcd_attach`はTinyUSB/Pio-USBが処理したattachイベント数、`hcd_remove`はremoveイベント数、`mount`/`umount`は列挙完了後のコールバック数である。attachは起動時に一度だけ記録され、抜き差しで変わらない。列挙完了もない。

Spotpearの製品ページが案内するRP2350-USB-A User Guideからリンクされた回路図には、USB-A D+から3.3 Vへ接続されるR13（1.5 kΩ）が記載されている。RP2350-USB-Aの実機調査では、このD+ pull-upがHostモードで常時attachと誤認され、hot-plugを妨げると報告されている。今回の起動時にattachが1回だけ出て抜き差しでremoveが出ない挙動と一致する。

- [Spotpear RP2350-USB-A User Guide](https://spotpear.com/index.php/wiki/Raspberry-Pi-Pico-2-RP2350-USB-A.html)
- [User GuideからリンクされたRP2350-USB-A回路図](https://files.waveshare.com/wiki/RP2350-USB-A/RP2350-USB-A.pdf)
- [RP2350-USB-A D+ pull-upの実機調査](https://qsantos.fr/2025/11/21/fixing-the-rp2350-usb-a-not-working-as-usb-host/)

このpull-upが実装されている基板では、firmwareだけで実デバイスのpull-upと区別できない。元の要件は基板変更なしであるため、実機リビジョンとR13実装の確認が先に必要。変更なしのままではUSB-A Host hot-plugを完成扱いにしない。

すべての機器を再接続したところ`mount=1 usb=0582:0003`へ変わった。uptimeも約1064秒から5秒へ戻っており、基板再起動後にSC-8850を列挙した。その後Descriptor条件を修正し、10:36版では`host=midi-open if=2 cables=6/6 IN=81 OUT=01`になり、ユーザーがMIDIデータ転送と発音を確認した。

10:27版では、MIDI Host class driverについて`interface_calls`、MIDI候補数、Descriptor parse失敗数、Endpoint open失敗数、open成功数、および最後に見たMIDI interfaceの番号/alternate/endpoint数/descriptor長を追加表示する。これでUSB全体のmount成功後にどの段階でMIDI interfaceが拒否されたかを実機で切り分ける。

10:27版の実機ログは`calls=3 candidates=0 parse_fail=0 ep_fail=0 opened=0`だった。10:29版で各Interfaceを出力したところ、SC-8850 Interface 2は`num=2 alt=0 class=ff sub=ff proto=00 ep=2 len=46`と確認できた。これは標準USB-MIDIのclass/subclassではなく、VID/PID `0582:0003`、Interface 2に限って許可するベンダー固有形式として実装した。汎用ベンダーInterfaceは従来どおり拒否し、native `midi_host_descriptor` testにこの条件を追加した。

10:36版のRP2350 buildとnative UT 5件は成功し、実機で`candidates=1 parse_fail=0 ep_fail=0 opened=1`、`host=midi-open if=2 cables=6/6`、MIDIデータ転送・発音まで確認した。全ケーブル両方向、長いSysEx、UM-1、抜き差し復旧は未確認。

## CDC診断実装の履歴とレビュー対象

`main.c` のCDC処理は、TinyUSB taskの後に実行しています。CDC RX callbackは`s`/`S`を状態照会コマンドとして処理します。

過去の実装では、Host mount/unmountイベントを先に一度だけ消費し、その時点で `tud_cdc_connected()` がfalseだとログを捨てていました。未コミット差分では次を変更しています。

- `tud_cdc_ready()` を使い、CDC interfaceのEndpointが準備できてから診断処理を行う
- CDC ready時に `CDC diagnostic ready` を送る
- Host mount/unmountイベントはCDC ready前には消費しない
- ログ出力とflushもCDC readyを条件にする
- DTR送信ゲート付き1024-byte診断リング、1秒周期status、`s`コマンド応答
- 16件Hostイベントqueue、HCD attach/removeおよびmount/umount counters
- Host enumeration bufferを512 bytesから2048 bytesへ拡大
- MIDI Host interface discovery/parser/endpoint-open diagnostic counters

レビューでは特に次を確認してください。

- TinyUSB 0.18.0で `tud_cdc_ready()` がtrueになるタイミングと、Windows usbser/RLoginが受信を開始するタイミング
- CDC ready直後に一度だけ書いた診断文字列が、端末を開く前に送信・消費・破棄される可能性
- `tud_cdc_write()` / `tud_cdc_write_flush()` の戻り値を無視している点とTX FIFO/Endpoint busy時の挙動
- CDC RX callbackのエコーが本当に受信確認になるか、RLogin側のローカルエコーと判別できる検証方法
- Hostイベントを単一の `host_event` に格納しているため、短時間のmount/unmountで上書き・合流する可能性
- `tuh_mount_cb()` が呼ばれない場合と、呼ばれているがCDCログだけ出ない場合を分ける計測点
- Type-A側VBUS、PIO-USB attach検出、PIO-USB Hostタスク、機器プロファイル／Descriptor解析のどこで停止しているかを確認する方法

現行の `tud_cdc_ready()` と `tud_cdc_connected()` の定義はSDKの `lib/tinyusb/src/class/cdc/cdc_device.c` にあり、後者はDTRを見ます。RLogin画面ではDTR `ALWAYS ON` が設定されています。

## 既存テスト・ビルド

```text
midi_profiles       PASS
midi_packet_queue   PASS
midi_host_descriptor PASS
midi_recovery       PASS
midi_route          PASS
RP2350 firmware build PASS
```

これらはプロファイル判定、キュー、Descriptor解析、復旧判定、ルーティング判定のネイティブUTです。USB Device/Host同時動作、CDCのWindows相互運用、PIO-USBのSC-8850列挙、実MIDI転送を検証するものではありません。

## 要求するレビュー結果

1. CDCログ無表示の原因候補をコード根拠付きで順位付けする。
2. `CDC diagnostic ready` を確実にRLoginへ届ける設計を示す（イベントを永続キューへ置く、CDC接続後に再送する、状態を別経路で出す等を比較）。
3. PC側CDC往復、CDC line state、Host attach、Host MIDI interface open、MIDI packet転送を個別に観測できる最小の計測案を出す。
4. 既存実装で実機確認へ進んでよい範囲と、先に直すべきコード不具合を分ける。
5. Type-A VBUSや機器固有仕様について、測定・一次資料なしに決めつけない。
