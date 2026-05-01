# UIAP-adafruit-sharp-lcd

## 概要

[CH32V003](https://www.wch-ic.com/products/CH32V003.html) を使用した
[UIAPduino](https://www.uiap.jp/uiapduino/pro-micro/ch32v003/v1dot4) に
[Adafruit製 SHARPモノクロメモリ液晶モジュール](https://ssci.to/3350) を接続し
PC-6001 SCREEN 4 グラフィック画面でのデモ同様の 160x90 の画像を
複数枚連続でアニメ表示するデモプログラムです。

ビルド環境には Arduino ではなく [`ch32fun`](https://github.com/cnlohr/ch32fun)
を使用しています。

この液晶用のArduinoライブラリでは 168x144ドット全体の3024バイトのメモリが必要ですが、
液晶仕様としては液晶側にもメモリを持っており書き込んだデータは保持されるため、
90ドットを複数ブロックに分割し160ドットを 40ラインずつ描画する、かつ、
各ブロックごとにデータを圧縮することで 16KB FLASH ROM / 2KB RAM の UIAPduine でも
複数枚描画を実現しています。

## ハードウェア接続

ブレッドボード接続イメージは https://x.com/tsutsuii/status/2038994480930709659
のポストを参照してください。

UIAPduino の各端子と液晶との接続については以下の表を参照してください。

|液晶(裏面表示)|(表面表示)| UIAPduino | CH32V003 | 備考          |
| ------------ | -------- | --------- | -------- | ------------- |
| VIN(3.3-5V)  | VIN      | 5V        | VDD      | 5V電源        |
| 3V3          | 3V3      | (未接続)  | (未接続) | 液晶側で生成  |
| GND          | GND      | GND       | VSS      | GND           |
| SCLK         | CLK      | PC5       | PC5      | SPIクロック   |
| MOSI         | DI       | PC6       | PC6      | SPIデータ     |
| CS           | CS       | PC0       | PC0      | LED接続       |
| EXTMOD       | EMD      | (未接続)  | (未接続) | Data Sheet参照|
| DISP         | DISP     | (未接続)  | (未接続) | Lで非表示     |
| EXTIN        | EIN      | (未接続)  | (未接続) | Data Sheet参照|

当該液晶の回路図および使用されている SHARP LS013B7DH05 液晶のデータシートは
[Adafruit Sharp Memory Display Breakout の Downloads and Links](https://learn.adafruit.com/adafruit-sharp-memory-display-breakout/downloads)
のページにあります。

CS の SPIスレーブ選択信号の接続先については、
後述のソースコードの `ls013_lcd.c` の
`LS013_SCS_PIN`, `LS013_SCS_PORT`, `LS013_SCS_BIT`
の定義をそれぞれ書き換えることで変更可能です。

## ソース構成

- `uiap_lcd_demo.c`
  - 画像表示出力のメインルーチン
- `ls013_lcd.c` `ls013_lcd.h`
  - SHARP LS013B7DH05 制御とコマンドによるラインデータ出力ルーチン
- `tick1m.c` `tick1m.h`
  - 時間計測用 1ms タイマ割り込みルーチン
- `uiap_image.c` `uiap_image.h`
  - 分割圧縮された画像データの展開と分割表示処理
- `dzx0_official.c`
  - ZX0公式C実装ベースの展開ルーチン
- `uiap_zx0_wrap.c` `uiap_zx0.h`
  - ZX0展開ルーチン用ラッパ
- `image_data.c` `image/image_data?.c`
  - 表示画像データ
- `funconfig.h`
  - ch32funビルド環境用ヘッダ

- `test_zx0_host.c`
  - 圧縮画像展開ルーチンをホストPCでテストするホストプログラム

- `pbm2uiap_zx0.c`
  - 160x90 or 90x160 の raw PBM 画像から表示データCソースを生成するホストプログラム
- `zx0_official.c`
  - 上記ツールで使用する ZX0公式実装ベースの圧縮ルーチン

## 液晶表示処理

- 160x90 画像を90°回転させて 90ドット+余白6ドット (12バイト) ✕ 160ライン分のデータを
  4分割して 40ライン (480バイト) 単位で圧縮したデータを展開して液晶に送信

- 上下168ドットのあまり 4ドット分は `0xff` の白表示固定
- 左右 144ドットのあまり 24ドット (3バイト) ✕2 も `0xff` の白表示固定

- メインルーチンで表示周期 (`FRAME_INTERVAL_MS`) までは待機、
  時間経過で指定された順番で画像表示関数を呼び出し

- 液晶仕様として 60Hz毎に極性反転信号をSPIコマンドで送信する必要があるため、
  1msタイマのカウント値を見て、画面表示中は表示コマンド中の極性ビットを 16ms毎に反転、
  メインループ待機中は明示的に16ms毎にコマンド送信

- 液晶のSPI送信データ仕様として、SPI通信データフォーマットが
  (少なくとも表示ラインを指定するバイトは) LSbit first で、さらに画像データ部は
  「SPIで最初に送信したビットが液晶左側のドット」というフォーマットなので、
  画像データとして圧縮前に (PCのVGAなどの一般的VRAMとは逆の) LSbit first となる
  VRAMデータのフォーマットで保持

## リポジトリ構成

`ch32fun` をビルド環境として使用するため git submodule として使用します。

ファイル構成は以下のとおりです。

```text
UIAP-adafruit-sharp-lcd/
  Makefile
  *.c
  *.h
  image/image_data?.c
  ch32fun/
```

ビルド用 `Makefile` で submodule 内の `ch32fun/ch32fun/ch32fun.mk` を
`include` することで `ch32fun` によるビルドができるようにしてあります。

## ビルド

submodule を含めて clone してください。

```sh
git clone --recursive https://github.com/tsutsui/UIAP-adafruit-sharp-lcd.git
cd UIAP-adafruit-sharp-lcd
```

`--recursive` なしで clone した場合は、submodule を手動で初期化してください。

```sh
git submodule update --init --recursive
```

その後、`make` または `gmake` でビルドします。`ch32fun` 側の仕様で
GNU make が必要です。

```sh
make
```

または

```sh
gmake
```

`ch32fun` 側に [NetBSDサポート](https://github.com/cnlohr/ch32fun/pull/873)
を入れてもらったので NetBSD 上でも pkgsrc の `cross/riscv64-none-elf-gcc`
を使用してのビルドも可能です。

## 書き込み

UIAPduino への書き込みには、`ch32fun` 同梱の `minichlink` を使用します。

デフォルトの `ch32fun` の flash コマンドは、元の rv003usb bootloader の
VID:PID を前提としているため、そのままでは UIAPduino への書き込みに失敗します。

このため、`Makefile` 内で flash コマンドを上書きし、UIAPduino の
PID (`0xb803`) を明示的に指定することで、`make flash` で書き込めるようにしています。

前述の `ch32fun` へのプルリクエストのマージされたので NetBSD 上でも pkgsrc の
[libhidapi](https://cdn.netbsd.org/pub/pkgsrc/current/pkgsrc/comms/libhidapi/index.html) と
[libusb1](https://cdn.netbsd.org/pub/pkgsrc/current/pkgsrc/devel/libusb1/index.html)
をインストールすれば `minichlink` を使った書き込みは可能ですが、
`xhci(4)` の場合は
[`xhci(4)` ドライバのバグ](https://gnats.netbsd.org/60074)
あるため書き込みができない状況が発生しやすいです。

書き込みは以下で行います。

```sh
sudo make flash
```

または

```sh
sudo gmake flash
```

## 画像データ

[ペテン師](https://www.nicovideo.jp/user/2744587) さんによる
[ニコニコ動画 sm40667075 インディアな香りのする春日部つむぎ](https://www.nicovideo.jp/watch/sm40667075)
の動画コメント内で公開されている春日部つむぎさんSD立ち絵を
縮小・モノクロ化・トリミングしたものを使用させていただいています。

画像データ用Cソース生成ツールの入力としては読み込みに特別なライブラリが不要な
raw PBMフォーマットを使用しています。この raw PBM フォーマットへの変換には
ImageMagick の `magick` コマンドや GIMP が使用可能です。
詳細は各ツールのマニュアルを参照してください。

## ライセンス

後述のものを除き 2条項 BSD ライセンスです。
詳細は添付の [`LICENSE`](LICENSE) ファイルを参照してください。

### 画像データ

[`image`](image) ディレクトリ以下の春日部つむぎさん画像の利用条件については
前述のペテン師さん動画内の配布zip内のドキュメントを参照してください。

### ZX0圧縮展開ルーチン

ZX0の圧縮ルーチンおよび展開ルーチンは
[GitHubのZX0リポジトリ](https://github.com/einar-saukas/ZX0)
の実装をベースにしています。

`dzx0_official.c` については
https://github.com/einar-saukas/ZX0/blob/main/src/dzx0.c
をベースに固定バッファ仕様として、ch32funでなるべく小さくなる修正をしています。

`zx0_official.c` については
https://github.com/einar-saukas/ZX0/blob/main/src/
以下の `compress.c`, `memory.c`, `optimize.c`, `zx0.c` をベースに
使用している圧縮データフォーマットに対応したインタフェースに修正したものです。

それぞれのファイルのライセンスについては
https://github.com/einar-saukas/ZX0/blob/main/README.md#license
を参照してください。

### ch32fun

`Makefile` および `funconfig.h` については
`ch32fun` の `examples/template/` 以下のファイルをベースにしています。
元のテンプレートは MIT license で配布されています。

また、`ch32fun` の git submodule 自体についても、
当該プロジェクトのライセンス条件を参照してください

## 注意事項

SHARP LS013B7DH05 液晶のデータシート上のスペックでは
SPIクロック上限は1.1MHzとされていますが、
今プログラムではそれを大幅に超える 6MHz で駆動しています。
こちらでは特に不具合は出ていませんが、この使用方法は自己責任でお願いします。
液晶の破損等が発生した場合も当方は責任は負いません。

Adafruit液晶モジュールをブレッドボードで組む場合、
液晶を配線に対してズレた状態で差してしまうと、
液晶の3.3V端子に5Vがかかってしまい液晶にダメージが入ることがあります（1敗）。
ブレッドボード配線および取り付け時は **電源投入前** に念入りに配線確認をしてください。

自分用に作ったものなので、 issue や pull request には対応できない場合があります。
