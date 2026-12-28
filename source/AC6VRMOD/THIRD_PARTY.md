# AC6VRMOD が使っている物・参考にした物

AC6VRMOD は、ファンが作った無料の MOD です。フロム・ソフトウェア、バンダイナムコエンターテインメント、Valve、ReShade、Khronos などの公式の物ではありません。
ゲームのデータは入っていません。公式のオンラインでは使わないでください。

AC6VRMOD 自身のソースは GPL-3.0 です（`LICENSE`）。この版のソースは `source.zip` にあります。コクピットなどのモデルは GPL ではありません（下の「モデル」）。

## 改変して使っている物

| 物 | 使った所 | 使用許諾 |
|---|---|---|
| EldenringVR（ERVR、Copyright (C) 2026 Ilya Mezerowsky、https://github.com/IlyaMez/EldenringVR 、a3be12e） | 両目の描画（`replay_stereo`）、画面の写し（`dx12_blit`）、HUD（`hud`）、フック（`midhook`）、ログ（`log`）。**2026-12 に AC6 用に改変しました。** 元のソースは `source.zip` の `参考/EldenringVR/` に、改変の中身は `CMakeLists.txt` にあります（組み立ての時に置き換えます） | GPL-3.0 以降（`licenses/EldenringVR-GPLv3.txt`） |

ERVR の作者は、この MOD に関わっていません。

## 組み込んでいる物・一緒に配っている物

| 物 | 形 | 使用許諾 |
|---|---|---|
| ReShade 6.8.0（https://github.com/crosire/reshade ） | `offline/ReShade64.dll`（公式の物をそのまま）と、MOD の中のヘッダー | BSD-3-Clause（`licenses/ReShade-BSD3.md`） |
| me3 0.13.0（https://github.com/garyttierney/me3 ） | `offline/me3/`（公式の物をそのまま） | MIT または Apache-2.0（`offline/me3/LICENSE-MIT`・`LICENSE-APACHE`） |
| MinHook 1.3.4（https://github.com/TsudaKageyu/minhook 、中に Hacker Disassembler Engine） | MOD の中に組み込み | BSD-2-Clause（`licenses/MinHook-BSD2.txt`） |
| OpenXR SDK のローダー 1.1.63（https://github.com/KhronosGroup/OpenXR-SDK ） | MOD の中に組み込み | Apache-2.0（`licenses/OpenXR-SDK-Apache2.txt`） |
| waifu2x-ncnn-vulkan 20250915（https://github.com/nihui/waifu2x-ncnn-vulkan ） | `offline/hdtex/bin/waifu2x/`（公式の物をそのまま。使う 1 つのモデルだけ）。設定の「AC のテクスチャ」で、別のプログラムとして動かす。この行が無い版には入っていない | MIT（`licenses/waifu2x-ncnn-vulkan-MIT.txt`） |
| waifu2x のモデル（nagadomi、https://github.com/nagadomi/waifu2x ） | 上のフォルダの `models-upconv_7_photo/` | MIT（`licenses/waifu2x-models-MIT.txt`） |
| ncnn（Tencent）、glslang、libwebp、dirent（Toni Rönkkö） | 上の waifu2x-ncnn-vulkan の中に組み込み | BSD-3-Clause など（`licenses/ncnn-BSD3.txt`・`glslang.txt`・`libwebp.txt`）、dirent は MIT（`licenses/dirent-MIT.txt`） |
| vcomp140.dll 14.44（Microsoft Visual C++ の OpenMP の部品） | 上のフォルダ。waifu2x-ncnn-vulkan の公式の zip に入っている物をそのまま | Microsoft の再頒布できるコード。Visual C++ の再頒布の条件に従い、変更しない |
| texconv 2026.5.8.1（DirectXTex、https://github.com/microsoft/DirectXTex ） | `offline/hdtex/bin/texconv.exe`（公式の物をそのまま）。上と同じ所で、別のプログラムとして動かす | MIT（`licenses/DirectXTex-MIT.txt`） |
| SMAA（https://github.com/iryoku/smaa ）。Copyright (C) 2013 Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro, Diego Gutierrez | 輪郭の階段を減らす処理として、書き直して MOD の中に組み込み | MIT（全文と、変えた所は `src/smaa.hpp` の始め） |
| JsonCpp | OpenXR のローダーの中に組み込み | パブリックドメインまたは MIT（`licenses/JsonCpp.txt`） |

`licenses/EldenringVR-third-party.md` は、ERVR に付いていた説明の写しです。AC6VRMOD では使っていない物も載っています。

## モデル（GPL ではありません）

`offline/addons/` の 9 つのファイルは、ほかの人が作ったモデルを、この MOD だけが読む形に変えた物です。どれも CGTrader の物で、使用許諾は「Royalty Free License (no AI)」です。取り出して使う事、これだけを人に渡す事、AI の学習に使う事はできません。詳しくは `licenses/MODELS.txt`。元のモデルと絵は入っていません。

| 物 | ファイル | 元 |
|---|---|---|
| コクピット | `cockpit.ac6mesh`・`cockpit.ac6near`・`cockpit.ac6surf`・`cockpit-fine.ac6surf` | 「Sci Fi Fighter Cockpit 7」（VattalusAssets） https://www.cgtrader.com/3d-models/space/spaceship/sci-fi-fighter-cockpit-7 |
| 操縦桿 | `stick.ac6mesh` | 「Aircraft control joystick」 https://www.cgtrader.com/3d-models/aircraft/military-aircraft/aircraft-control-joystick |
| 手袋 | `glove.ac6mesh` | 「Gloves Qa」 https://www.cgtrader.com/free-3d-models/character/clothing/gloves-qa |
| パイロット | `pilot.ac6mesh`・`pilot.ac6cloth`・`pilot-fine.ac6cloth` | 「Teci Model based of some concept art」 https://www.cgtrader.com/free-3d-models/military/military-character/teci-model-based-of-some-concept-art |

操作説明の絵（`offline/guide/`）は、このコクピットと操縦桿を描いた物です。同じく、AI の学習には使えません。

## 参考にした物（ファイルは入っていません）

| 物 | どう使ったか |
|---|---|
| ac6-freecam（vswarte）と、その 1.09 用の移植（BasicHuman103115） | カメラを読み書きする 2 か所の場所と、並び方の手がかり |
| IGCS-GITC（ghostinthecamera）、InjectableGenericCameraSystem（Frans Bouma） | 上の移植の、カメラの方法の元（BSD-2-Clause） |
| The Grand Archives の AC6 用チート表 | 自機の場所、EN、倒れない印の手がかり（GPL-3.0）。1.09 では自分で読み直しました |
| SoulsFormats（soulsmods） | ゲームのファイルの並び方の資料 |
| 協力プレイ MOD（Nexus の armoredcore6firesofrubicon/mods/3） | 機能の参考だけ。関係の無い別の MOD です |
| First Person Camera、Coral Vision、Aftermath | 動きと説明を読んだだけ |
