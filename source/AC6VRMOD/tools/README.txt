AC6 VR MOD {version}
================

日本語の説明は下にある。

This is a VR mod for ARMORED CORE VI FIRES OF RUBICON (Steam). Official online play is not
available, only this mod's COOP. It also has a cockpit view for the monitor, without a headset.

The models of the cockpit, the gloves, the pilot and the control sticks were made by others and are not under
the GPL. Do not take them out, pass them on by themselves or use them to train AI: see licenses\MODELS.txt.

INSTALL
1. Install the Steam version of ARMORED CORE VI. Start it once, go to the title screen, then close it.
2. In Steam: Manage -> Browse local files. The game's folder opens.
3. Put AC6VR.exe into it, beside the folder "Game". (Opened anywhere else, it looks for the game that Steam knows.)
4. Open it there. It makes the folder AC6VRMOD (about 200 MB) and opens the settings. AC6VR.exe has no signature, so
   Windows may say "Windows protected your PC" at the first start: it does not know the file. That does not tell a
   changed file from the right one. The SHA-256 does. Compare it with the one on the page where the mod is published,
   or ask the person you got it from: in PowerShell, type Get-FileHash and a space, and drag AC6VR.exe into the
   window. If the two differ, do not open it.
5. The mod now takes what it needs from your own game (a few seconds, and again after an update of the game). The
   game's files are only read, and the result stays in the folder AC6VRMOD.
6. "MOD on" is already chosen. "Play" in Steam now starts the mod too, until you choose "MOD off".

PLAY
- For VR, connect the headset and start your PC VR software (SteamVR) first. Then press the button at
  the bottom of AC6VR.exe, or "Play" in Steam: both follow "MOD on" and "MOD off".
    MOD on     the game with this mod. It uses a save of its own, which begins as a new one.
               No official online play, only this mod's COOP
    MOD off    the normal game. Online works as usual
- In AC6VR.exe, "Shown on" is VR or Desktop (the monitor; the first choice on a PC without VR software),
  and "View" is the cockpit or the game's own camera. Some settings can also be changed during a mission:
  "VR MENU" in the pause menu.
- In VR MENU or AC6VR.exe, set Cutscenes to Cockpit to follow your AC in cutscenes. The garage launch
  and shots without a usable seat keep the original camera. Changes take effect from the next cutscene.
- In VR, menus and loading are on a flat screen in front of you. In your AC the picture turns
  to stereo by itself. The short arrival at the start of a sortie is seen from your seat.
- In VR, the game's window on the monitor shows what one of your eyes sees, with the HUD, to be watched or streamed. It
  fits the monitor. A program that captures the game instead of the window still gets the full resolution.
{hdtex}- In AC6VR.exe, select "High detail" under "AC textures" to make higher resolution textures from your game files.
{hdtex}  Allow about 14 GB of free space. Select "Standard" to use the original textures again.
- About half of the missions start in a dark cockpit, and you switch it on by hand. Nothing starts by itself. In VR: the 8
  switches, then the button that blinks. With a gamepad, press A once; on the keyboard, Z once: the pilot's hands work
  the switches. (The A of a VR controller does not do that.) Until the cockpit runs, you can neither attack nor move.
  Where your AC has just come down or slid in by itself, in the arena, in training and in AC TEST, the power is on.
  With the setting "Manual start-up" off you can move at once, in every mission.
- Which missions begin with the power already on is listed in offline\addons\AC6VR.mission.txt. You can change it with
  Notepad: each line is the number of a mission and "cold" (dark) or "running" (on).
- Controls: a gamepad and the keyboard work as in the normal game. VR controllers hold the control
  sticks of the cockpit. "Controls" at the bottom of AC6VR.exe, and "VR CONTROLS" in the pause menu, show
  the parts of the cockpit and what they do, the menus and the garage with VR controllers, and the gamepad.
- You need only one of the two. VR controllers alone are enough for the whole game, the menus and the garage as well. You
  can also play all of it with a gamepad alone, but without ARM TRACE and some switches and levers of the consoles.
- The nine buttons on the right console change settings during a mission: how the right control stick works, the
  Stabilizer (STB: it keeps your AC's moves, hits and falls from swinging the seat), and which parts of your own AC you
  see. "Controls" names each of them. The lamps of STB and DMP are lit unless they are off, the others while the setting
  is not the first one.
- Just before the right control stick are, from the left, ACCESS, for wrecks, doors, lifts and terminals, REPAIR KIT,
  which uses one repair kit, and AUTO SCAN, which is lit while it is on. The thumbsticks do the same.
- ALLY TAG, below LEVER DETACH on the right console, shows your allies' names and AP above their ACs in co-op. It is off
  at first and lit while on. "Ally tag" in VR MENU and in AC6VR.exe is the same setting.
- DISPLAY / SEE-THROUGH, the round button at the lower left of the centre display, lets the view outside show through
  behind the readouts of that display. Each push changes it: out is normal, as at first, in is see-through. "Centre
  display" in VR MENU and in AC6VR.exe is the same setting.
- LEVER DETACH, on the right console, lets you take the control sticks off their mounts. It is off at first and lit while
  on. "Lever detach" in VR MENU and in AC6VR.exe is the same setting. Press it and grip a control stick: it comes off and
  stays in your hand, also when you open it. Press the key again and bring the stick close to its mount to put it back.
  While they are off:
    left thumbstick       move                       press: assault boost
    right thumbstick      aim and turn               press: target assist
    triggers              left and right arm weapon
    GRIP                  left and right shoulder weapon
    right A (lower)       jump / ascend
    right B (upper)       quick boost
    left A (lower)        boost on, off              (Quest: X)
    left B (upper)        tap: scan                  (Quest: Y)
      while you hold it   right thumbstick up: repair kit    down: access
  Vive has its two menu buttons instead of left B. They do the same as with the control sticks on their mounts.
  Where something is there to be gripped, like PITCH LOCK, GRIP moves that and fires nothing. Nor does it fire while you
  point at a key. On the Index, squeeze quickly; a slow squeeze has to be hard. When a mission asks you
  something, keep the thumbsticks in the middle for half a second, then flick one of them right over to the answer.
- SENS, the four small levers in front of each control stick, sets how that stick answers. Lift one with the tip of your
  index finger or thumb: the other three drop, and the lamp behind it is lit. With 1 you tilt the stick a lot to go
  fast, with 4 a little is enough. The left stick starts at 4, the right one at 3; what you choose is kept. "Left control
  stick: sensitivity" and "Right control stick: sensitivity" in VR MENU and in AC6VR.exe are the same settings.
- Your AC stops when you let go of the left stick, or when you keep it near the middle for 0.3 seconds. With a lower
  SENS that middle is wider.
- The pause menu in VR: push SYSTEM, the upper right key on the left console. Pulling up the striped ring of the seat
  opens it too.
- REBOOT, the round button in the stripes on the left console, restarts your AC. The power goes out but for a small light
  overhead, and you cannot control the AC until it runs again; the game goes on. A gauge on the instruments fills by
  itself. When IGNITION blinks, press it. SYSTEM, the striped ring and Esc work all the while.
- Shot down in co-op, the 8 switches stay up. Their lamps come back one by one, blinking red, then green. Once an ally has
  been close to you for 5 seconds and all are green, press IGNITION.
- MASTER, the lever right of COM on the left console, is the volume of everything: up (VOL+) is a little louder, down
  (VOL-) a little quieter, the middle is normal. It counts during a sortie only, and stays where you put it.
- PITCH LOCK, the lever on the right console, is there against motion sickness. It is on at first (down): the
  cockpit tilts with your AC, but your view stays level. Grip it and push it up: your view tilts with the cockpit.
  It stays as you left it. "Pitch lock" in VR MENU and in AC6VR.exe is the same setting.
- Right thumbstick to the left: level the aim. The way you face stays as it is. Hold it right for 3 seconds to recenter.
  Your right hand vibrates during the hold. This works in menus, cutscenes and ARM TRACE, even off the levers.
  Return to centre before another hold. Neither works while a control stick is off its mount (LEVER DETACH).
  Vive wands have no thumbstick.
- Recenter in VR: F1 on the keyboard. In the cockpit you can also grab the striped lever at the right of the seat, let
  go at once, and look straight ahead.
- In films and outside a sortie, pressing the right thumbstick is START (two short presses skip a film; in the garage it
  opens the system menu), and pressing the left one is SELECT (the photo mode in the garage). Vive: the two menu buttons.
- If your own body in the seat looks too large or too small, choose your height with "Body size".
- The language follows the game's own. Top right in AC6VR.exe you can choose another one.
- The mod uses a save of its own (AC60000.ac6vr), not your normal one. It begins as a new one. To go on from your normal
  save, choose "Copy your save" in AC6VR.exe before the first start, or later "More", "The mod's save". The one before is
  kept.
- Other mods are loaded too, when AC6VR.exe finds one setup of me3 or ModEngine 2, or a folder "mod", in the game's
  folder. With none or several, press "Choose mods" under "More". The row "Other mods" there says what is used, and
  turns it off. Some mods will not work, among them ReShade and others that change how the game draws, and those that
  change the game's program. In co-op, everyone needs the same ones.
- While you play, the mod changes some of the game's graphics options. They come back when the game ends.

PLAYING ONLINE
- With the mod on, official online play is not available, only this mod's COOP. The game's online play has a cheat
  protection, and the mod runs without it. Co-op is the mod's own: COOP in the garage menu, for up to 4 friends on
  Steam with the same version of the mod. It goes over Steam, and connects to nobody before you choose it. It is
  new: there may be faults left.
- Voice chat in co-op: COM on the left console is your own voice only; with it off you still hear your allies. MUTE
  silences their voices, VOL is how loud they are: draw small circles on the knob with a fingertip, clockwise for louder.
  How loud it is now stands on the instruments for 3 seconds. All three stay as you left them, also when you start the
  game again, and the voices go on while the game loads. While COM is on, your allies hear you even with the headset off:
  turn COM off when you leave your seat.
- To play online, choose "MOD off" in AC6VR.exe, then start the game as usual.

WHAT IT CHANGES ON YOUR PC
- In the game's folder, besides AC6VR.exe and AC6VRMOD, one file while the mod is on:
  Game\start_protected_game.exe, which Steam starts. The original is kept beside it, and "MOD off" puts it
  back. If Steam puts it back by itself (after an update), open AC6VR.exe once. The zips of bug
  reports are made in this folder too.
- Outside of it: the mod's save beside your normal one (in %APPDATA%\ArmoredCore6), the logs of the loader me3
  (%LOCALAPPDATA%\garyttierney\me3), and small temporary files (%TEMP%\ReShade and %TEMP%\AC6VR).

REQUIREMENTS
- The Steam version of the game, 1.09 (regulation 1.09.1). The mod does not start with another version.
- Windows 10 or 11 (64 bit), and Steam running.
- For VR: a headset with an OpenXR runtime. The mod is made for SteamVR.
- Graphics card for VR: the picture is drawn twice, once for each eye. Measured on one PC only (RTX 4080,
  2560x1440, simulated headset): just about enough for 72 Hz, not for 90 Hz.
- VR controllers with a table of their own: Valve Index, Quest 2 / 3 / 3S / Pro, Windows Mixed Reality,
  HTC Vive. Only the Valve Index has been tried with real controllers so far, the others with
  simulated input.

IF SOMETHING GOES WRONG
AC6VR.exe says why the game could not be started, and what to do. "Last start" shows how the last one went.
If that does not help, see REPORT A BUG.
- AC6VR.exe does not open, or "A file of the mod is missing": an antivirus may have quarantined a file.
  Check its list, then open the AC6VR.exe in the game's folder: it puts the file back.
- "AC6 is not here": AC6VR.exe is in the wrong place. See INSTALL 2 and 3.
- "Another mod is in the folder": move the file that it names (dxgi.dll, for example) somewhere else. If AC6VR.exe says
  that the two can be used together, turn on "Other mods" instead.
- The game does not run well with your other mods: turn "Other mods" off under "More" in AC6VR.exe, and try again.
- "The mod does not support this version of the game": it needs a newer mod. Until then, play with "MOD off".
- The game's window stays black at the first start, or at the first after an update: the mod is getting ready.
  Wait a minute or two.
- "No headset was found", "No VR software is set", or the headset stays empty: start SteamVR and check that
  the headset is on. In the settings of SteamVR, set SteamVR as the current OpenXR runtime.
- The picture in the headset is gone: check the headset and SteamVR. It returns by itself; if not, press F8 twice.
- "AC6 and the headset are on different graphics cards": in the graphics settings of Windows, set
  armoredcore6.exe to High performance.
- No sound in the headset: before you start the game, set the headset as the output device in Windows.
- The controls do nothing: click the game's window once. It has to be the one in front.
- The cockpit stays dark: switch it on (see PLAY), or turn "Manual start-up" off.
- The colours or the brightness are wrong: turn HDR off in the game's options.
- It stutters in VR: choose a lower "Resolution" and turn on "Coarser edges of the view". In your headset's
  software, a lower render resolution or 72 Hz helps too.
- "Play" in Steam does not start the mod: open AC6VR.exe. It says why.

REPORT A BUG
1. In the pause menu, choose "VR MENU", "Record a problem", "Record" (in a mission, AC TEST, the arena or training).
2. Close the menu and show the bug again. The next 30 seconds are recorded, and a zip is made in the game's folder.
   Its name appears at the top edge of the picture.
3. If the game does not start or ends on its own, press "Report a problem" in AC6VR.exe. That is all: everything there is
   goes into one zip, and its folder opens. It has the last start and the eight before it, the settings and the
   recordings, so you can start the game again first.
4. Send the zip with a short description of the bug to the person you got the mod from. It is never larger than 18 MB:
   Discord takes it as it is.
Nothing is ever sent by itself. User names, the name of the PC, folders and Steam IDs are taken out of the
texts. Pictures stay as they are: please check that they show nothing personal.

UPDATE
"Check for updates" in AC6VR.exe looks for a newer one and downloads it when you say so. In the garage,
select MOD UPDATE below OPERATION, select Yes to download or No to go back. Once the download is ready, quit the game
normally. The mod installs the update and restarts the game. To cancel, select MOD UPDATE again. Leave co-op first.
To update by hand, close the game, replace the AC6VR.exe in the game's folder with the newer one, and
open it. Your settings, your saves and what was made from the game stay, and so does AC6VR.mission.txt if you
changed it. The replaced files of the last three updates are kept in AC6VRMOD\backup.

REMOVE
Close the game, choose "MOD off" in AC6VR.exe, then delete the folder AC6VRMOD and AC6VR.exe. What the mod took
from the game goes with it. (If you deleted them with the mod on: the next "Play" in Steam puts the game's own file back
by itself.) The mod's save, the zips, the logs and the temporary files named above stay.

LICENSE
Made by a fan, not by FromSoftware or Bandai Namco. The program and its source (source.zip) are under the GPL-3.0:
see LICENSE. The nine model files are not: see licenses\MODELS.txt. THIRD_PARTY.md (in Japanese) lists what the
mod uses and what it is based on, and the folder licenses has the terms.
Used: ReShade (BSD-3-Clause), me3 (MIT or Apache-2.0), OpenXR loader (Apache-2.0), MinHook (BSD-2-Clause),
code of the ELDEN RING VR mod (GPL-3.0).
{hdtex}For "AC textures", as separate programs: waifu2x-ncnn-vulkan (MIT; ncnn, glslang, libwebp and dirent are
{hdtex}inside) and texconv of DirectXTex (MIT).


日本語
======

ARMORED CORE VI FIRES OF RUBICON（Steam 版）を VR で遊ぶための MOD の【テスト版】。
公式のオンラインは使用できず、このMODのCOOPのみ使用できます。
ヘッドセット（HMD）なしで、モニターにコクピットを表示する事もできる。

コクピット、手袋、パイロット、操縦桿のモデルは、ほかの人が作った物で、GPL ではない。取り出す、これだけを人に渡す、
AI の学習に使う、のどれもしない事。詳しくは licenses\MODELS.txt。

入れ方
1. Steam 版の ARMORED CORE VI を入れる。一度起動し、タイトル画面まで進めてから終了する。
2. Steam で「管理 → ローカルファイルを閲覧」。ゲームのフォルダが開く。
3. AC6VR.exe を、その中（「Game」フォルダの隣）に置く。ほかの場所で開いた時は、Steam のゲームの場所を探して入れる。
4. そこで開く。AC6VRMOD フォルダ（約 200 MB）が作られ、設定の画面が開く。署名が無いので、初めて開く時に
   「Windows によって PC が保護されました」と出る場合がある。Windows がまだ知らないファイル、という意味で、正しい物か、
   変えられた物かは分からない。それは SHA-256 で分かる。MOD を公開しているページの値か、この MOD をくれた人に聞いた
   値と見比べる。PowerShell で Get-FileHash と空白を打ち、AC6VR.exe を窓に落として Enter を押すと出る。違う時は開かない。
5. 続けて、MOD に必要なデータを、自分のゲームから取り出す（数秒。ゲームの更新の後にも行う）。ゲームのファイルは
   読むだけで、取り出した物は AC6VRMOD フォルダの中に置く。
6. 初めから「MOD オン」になっている。Steam の「プレイ」も MOD の起動に変わり、「MOD オフ」を選ぶと元に戻る。

始め方
- VR では、HMD をつなぎ、先に PC の VR のソフト（SteamVR）を起動する。その後、AC6VR.exe の下の起動ボタンか、
  Steam の「プレイ」を押す。どちらも「MOD オン」「MOD オフ」の選択に従う。
    MOD オン    この MOD を適用して起動する。MOD 専用のセーブを使用し、初めは新しいセーブで始まる
                公式のオンラインは使用できず、このMODのCOOPのみ使用できます
    MOD オフ    通常の AC6 を起動する。オンラインも使用できる
- AC6VR.exe の「表示先」で VR かデスクトップ（モニター）を、「画面」でコクピットか通常画面（ゲーム本来の視点）を
  選ぶ。VR のソフトが無い PC では、「表示先」は初めからデスクトップ。設定の一部は、出撃中もポーズメニューの
  「VR MENU」で変更できる。
- VR MENUかAC6VR.exeの「カットシーンの表示」で「コクピット」を選ぶと、自機が映る演出を席から見られる。
  格納庫からの出撃と、席が特定できない場面は通常の視点。変更は次の演出から有効。
- VR では、メニューと読み込みは目の前の平らな画面に出る。機体に乗ると、自動で立体になる。
  出撃の始まりの短い場面は、コクピットから見る。
- VR の間、モニターのゲームの窓には、片方の目に見えている絵が、HUD ごと出る。観戦や配信に使える。窓はモニターに
  収まる大きさになる。窓ではなくゲームを取り込むソフトでは、「解像度」で選んだ画素数のまま録れる。
- 約半分のミッションは、電源の落ちた暗いコクピットから始まり、手動で起動する。自動では起動しない。VR では 8 つの
  スイッチを入れ、点滅したボタンを押す。ゲームパッドは A、キーボードは Z を 1 回押すと、パイロットの手がスイッチを
  入れて起動する（VR コントローラーの A では起動しない）。起動するまで、攻撃も移動もできない。機体が降下や滑り込みで
  着いた直後のミッション、アリーナ、訓練、AC TEST は、起動済みで始まる。
  設定の「出撃ごとの起動操作」を切にすると、どのミッションでも、出撃直後から操縦できる。
- 起動済みで始まるミッションの一覧は、offline\addons\AC6VR.mission.txt にある。メモ帳で変更できる。1 行に、
  ミッションの番号と、cold（電源が切れている）か running（起動済み）を書く。
{hdtex}- AC6VR.exe の「AC のテクスチャ」で「高精細」を選ぶと、この PC のゲームデータから高解像度の画像を作ります。
{hdtex}  全部作る場合は約 14 GB の空き容量が必要です。「標準」に戻すと元の画像で遊べます。
- 操作：ゲームパッドとキーボードは、通常の AC6 と同じ。VR のコントローラーでは、コクピットの操縦桿を握って
  動かす。各部の名前と働き、VR コントローラーでのメニューとガレージの操作、ゲームパッドの操作は、AC6VR.exe の
  下の「操作説明」と、ポーズメニューの「VR操作説明」で見られる。
- どちらか一方だけで遊べる。VR コントローラーだけで、メニューとガレージも含めて全部を操作できる。ゲームパッド
  だけでも、最後まで遊べる。その時は、ARM TRACE と、操作盤のスイッチやレバーの一部を使用できない。
- 右の操作盤の 9 つのボタンで、右の操縦桿の動かし方、スタビライザー（STB。自機の動作、被弾、ダウンで操縦席が振ら
  れるのを抑える）、自機の表示などを、出撃中に変更できる。それぞれの働きは「操作説明」にある。STB と DMP のランプは
  オフ以外で、ほかは初めの設定から変えた時に点灯する。
- 右の操縦桿のすぐ前に、左から、ACCESS（残骸、扉、リフト、端末を使う）、REPAIR KIT（リペアキットを 1 つ使う）、
  AUTO SCAN（自動スキャン。入の間だけ点灯する）がある。スティックでも、同じ事ができる。
- 右の操作盤の、LEVER DETACH の下の ALLY TAG は、協力プレイで、僚機の名前と AP を機体の上に表示する。初めはオフで、
  オンの間だけ点灯する。「VR MENU」と AC6VR.exe の「僚機の名前」も、同じ設定。
- 正面モニターの左下の丸いボタン DISPLAY / SEE-THROUGH は、モニターの字の後ろに、外の景色を透かして見せる。押し込む
  たびに替わり、出ている時が通常（初めはこちら）、押し込まれている時が透過。「VR MENU」と AC6VR.exe の
  「正面モニターの透過」も、同じ設定。
- 右の操作盤の LEVER DETACH は、操縦桿を基部から外せるようにする（操縦桿分離モード）。初めはオフで、オンの間だけ
  点灯する。「VR MENU」と AC6VR.exe の「操縦桿分離モード」も、同じ設定。押してから操縦桿を握ると外れ、手を開いても
  手に付いたままになる。戻す時は、もう一度押し、操縦桿を基部へ近づける。外れている間の割り当て：
    左のスティック　　移動　　　　　　　押す：アサルトブースト
    右のスティック　　照準と旋回　　　　押す：ターゲットアシスト
    左右のトリガー　　左右の手武器
    左右の GRIP　　　 左右の肩武器
    右の A（下）　　　ジャンプ／上昇
    右の B（上）　　　クイックブースト
    左の A（下）　　　ブーストの入・切（Quest は X）
    左の B（上）　　　短く押して離す：スキャン（Quest は Y）
      押している間　　右のスティックが、上：リペアキット　　下：アクセス
  Vive では、左の B の代わりに、左右のメニューボタンを使う。働きは、操縦桿が基部に付いている時と同じ。
  PITCH LOCK など、握って動かす物の所で握った時は、そちらが動き、肩武器は出ない。キーを指差している間も出ない。
  Index では、すばやく握る。ゆっくり握る時は、強く握り込む。ミッション中の
  質問には、スティックを真ん中で 0.5 秒止めてから、どちらかを答えの側へ素早く倒し切る。
- 操縦桿の手前にある 4 つの小さいレバー SENS で、その操縦桿の感度を選ぶ。人差し指か親指の先で 1 つ上げると、
  ほかの 3 つは下がり、上げたレバーのランプが点く。1 は大きく倒すと速くなり、4 は少し倒すだけで速くなる。初めは、
  左が 4、右が 3。選んだ段は次回も使用する。「VR MENU」と AC6VR.exe の「左の操縦桿の感度」「右の操縦桿の感度」も、
  同じ設定。
- 左の操縦桿から手を離すか、中央の近くに 0.3 秒置くと、機体が止まる。その範囲は、SENS が低いほど広い。
- VR のポーズメニュー：左の操作盤の、右上のボタン SYSTEM を押す。座席の縞の輪を上へ引いても開く。
- 左の操作盤の、縞の中の丸いボタン REBOOT は、機体を再起動する。電源が落ちて頭上の小さい灯りだけになり、起動し直す
  まで操作できない。その間も、ゲームは進む。計器盤のゲージがひとりでに溜まり、IGNITION が点滅したら押す。
  SYSTEM と座席の縞の輪、キーボードの Esc は、その間も使える。
- 協力プレイで撃墜された時、8 つのスイッチは上がったまま。ランプは 1 つずつ赤の点滅で戻り、緑に変わる。味方が
  近くに 5 秒いて、全部緑になったら、IGNITION を押す。
- 左の操作盤の、COM の右のレバー MASTER は、全体の音量：上（VOL+）で少し大きく、下（VOL-）で少し小さく、
  真ん中が標準。出撃中だけ効き、位置は次の起動にも残る。
- 右の操作盤のレバー PITCH LOCK は、酔い対策。初めは入（下）で、コクピットが傾いても、視点は水平のまま。
  握って上げると、視点もコクピットや機体と一緒に傾く。位置は次の起動にも残る。
  「VR MENU」と AC6VR.exe の「ピッチロック」も、同じ設定。
- 右のスティックを左へ倒す：照準の上下を水平に戻す。左右の向きは変わらない。右へ3秒間倒すと位置合わせ。
  入力中は右手が振動する。操縦桿を離していても、メニュー、演出、ARM TRACE 中でも使える。
  もう一度合わせる時は一度中央へ戻す。操縦桿を基部から外している間（LEVER DETACH）は、どちらも働かない。
  Vive ワンドには親指スティックがない。
- VR の位置合わせ：キーボードの F1。コクピットでは、座席の右のトラ模様のレバーを短くつかんで離し、正面を
  向いてもよい。
- ムービーと、出撃していない画面では、右のスティックの押し込みが START（ムービーは短く 2 回でスキップ、
  ガレージではシステムメニュー）、左のスティックの押し込みが SELECT（フォトモード）。Vive は、左右のメニューボタン。
- 操縦席の自分の体が大きすぎる、または小さすぎる時は、「体格」で自分の身長に近いものを選ぶ。
- 言語はゲームの言語に合わせる。AC6VR.exe の右上で選び直せる。
- セーブは MOD 専用の物（AC60000.ac6vr）を使い、普段の物は使わない。初めは新しいセーブで始まる。
  普段のセーブの続きから始める時は、最初の起動の前に、AC6VR.exe で「今のセーブを写す」を選ぶ。後から写す時は、
  「そのほか」の「MOD 用のセーブ」。前の物は控えに残る。
- ほかの MOD も一緒に読み込む。AC6VR.exe が、ゲームのフォルダで me3 か ModEngine 2 の設定、または mod フォルダを
  1 つ見つけた時は、それを使う。見つからない時と、いくつかある時は、「そのほか」の「MOD を選ぶ」で指定する。使う物は
  「ほかの MOD」の行に出て、オフにもできる。動かない MOD もある（ReShade など描画を変える物、ゲームのプログラムを
  変える物など）。協力プレイは、全員が同じ MOD にする。
- 遊ぶ間だけ、ゲームの画質の設定を一部変える。ゲームの終了時に元へ戻す。

オンライン
- MOD オンの間、公式のオンラインは使用できず、このMODのCOOPのみ使用できます。
  ゲームのオンラインには不正対策の仕組みがあり、MOD はそれを使わずに動くため。
  協力プレイは MOD 自身の機能：ガレージの COOP から、同じ版の MOD を入れた Steam のフレンドと、4 人まで出撃できる。
  Steam でつなぎ、COOP で選ぶまで誰ともつながらない。新しい機能で、不具合が残っている事がある。
- 協力プレイの声：左の操作盤の COM は、自分の声だけの入・切。切でも、味方の声は聞こえる。MUTE は味方の声を止め、
  VOL は味方の声の音量を変える（つまみに指先を当てて、小さく円を描く。右回りで大きく、左回りで小さく。今の音量は、
  計器盤に 3 秒出る）。3 つとも、次の出撃や起動にも残る。声は、読み込みの間もつながったまま。COM が入の間は、HMD を
  外しても声が届く。席を離れる時は、COM を切る。
- オンラインで遊ぶ時は、AC6VR.exe で「MOD オフ」を選んでから、通常どおり起動する。

PC の中で変わる物
- ゲームのフォルダでは、AC6VR.exe と AC6VRMOD フォルダのほかに、MOD オンの間だけ 1 つ。Steam が起動する
  Game\start_protected_game.exe を替える。元のファイルは隣に取ってあり、「MOD オフ」で元に戻る。ゲームの
  更新などで Steam が元に戻した時は、AC6VR.exe を一度開く。不具合の報告の zip も、このフォルダにできる。
- それ以外の場所では、普段のセーブの隣（%APPDATA%\ArmoredCore6 の中）の MOD 専用のセーブ、読み込み役（me3）の
  記録（%LOCALAPPDATA%\garyttierney\me3）、一時ファイル（%TEMP%\ReShade と %TEMP%\AC6VR）。

必要な物
- Steam 版のゲーム、バージョン 1.09（レギュレーション 1.09.1）。ほかのバージョンでは、MOD は起動しない。
- Windows 10 か 11（64 ビット）。Steam が動作している事。
- VR には、OpenXR に対応した HMD。この MOD は SteamVR 向けに作っている。
- VR のグラフィックボード：左右の目に 1 枚ずつ、2 回描くので重い。測ったのは 1 台だけで（RTX 4080、2560×1440、
  模擬の HMD）、72 Hz にほぼ足り、90 Hz には足りない。
- 割り当て表のある VR のコントローラー：Valve Index、Quest 2 / 3 / 3S / Pro、Windows Mixed Reality、HTC Vive。
  実物で試したのは、まだ Valve Index だけ。ほかは模擬の入力で確かめた。

困った時は
起動できない時は、AC6VR.exe に原因と直し方が出る。「直前の起動」には、前回の結果が出る。直らない時は「不具合の報告」へ。
- AC6VR.exe が開かない、「MOD のファイルが無い」と出る：ウイルス対策ソフトがファイルを隔離した場合がある。隔離の
  一覧を確認し、ゲームのフォルダの AC6VR.exe を開くと、入れ直される。
- 「ここには AC6 が無い」：AC6VR.exe の置き場所が違う。「入れ方」の 2 と 3 を見る。
- 「ほかの MOD のファイルがある」：表示されたファイル（dxgi.dll など）を、別の場所へ移す。一緒に使えると出た時は、
  「ほかの MOD」をオンにしてもよい。
- ほかの MOD を入れていて、うまく動かない：AC6VR.exe の「そのほか」で「ほかの MOD」をオフにして、もう一度起動する。
- 「ゲームの今のバージョンに対応していない」：新しい MOD が要る。出るまでは「MOD オフ」で遊ぶ。
- 最初の起動や、更新の後の起動で、ゲームの窓が黒いまま：MOD が準備をしている。1～2 分待つ。
- 「HMD が見つからない」「VR のソフト（OpenXR のランタイム）が設定されていない」、HMD に何も映らない：SteamVR を
  起動し、HMD の電源と接続を確認する。SteamVR の設定で、SteamVR を現在の OpenXR ランタイムにする。
- HMD の映像が途中で消えた：HMD と SteamVR を確認する。つながると自動で戻る。戻らない時は F8 を 2 回押す。
- 「別の GPU につながっている」：Windows の「グラフィックの設定」で、armoredcore6.exe を「高パフォーマンス」にする。
- HMD から音が出ない：ゲームを起動する前に、Windows の音の出力先を HMD にする。
- 操作が効かない：ゲームの窓を一度クリックする。いちばん手前にある時だけ操作できる。
- コクピットが暗いまま：電源を入れる（「始め方」を見る）。または「出撃ごとの起動操作」を切にする。
- 色や明るさがおかしい：ゲームの設定で、HDR を切にする。
- VR の動きがかくつく：「解像度」を下げ、「視野の端を粗く描く」を入にする。HMD のソフトの側で、描画の解像度を
  下げるか、72 Hz にするのも効く。
- Steam の「プレイ」で MOD が始まらない：AC6VR.exe を開く。理由が出る。

不具合の報告
1. ポーズメニューの「VR MENU」→「不具合を記録」→「記録する」を選ぶ（ミッション、AC TEST、アリーナ、訓練）。
2. メニューを閉じ、不具合をもう一度起こす。再開した後の 30 秒間を記録し、ゲームのフォルダに zip を作る。できると、
   画面の上の端に zip の名前が出る。
3. ゲームが起動しない時や、途中で終わった時は、AC6VR.exe の「問題を報告」を押す。それだけで、残っている記録が全部
   入った zip ができ、そのフォルダが開く。直前の回とその前の 8 回分、設定、不具合の記録が入るので、先に起動し直しても
   良い。
4. その zip と、何が起きたかの短い説明を、この MOD をくれた人に送る。大きさは 18 MB までなので、Discord でそのまま
   送れる。
自動で送信する事はない。文字からは、ユーザー名、PC の名前、フォルダの場所、Steam ID を消す。画像はそのまま入るので、
個人情報が写っていないか確認する。

更新
AC6VR.exe の「更新を確認」で、新しい物を探し、選ぶとダウンロードする。ガレージに新しい版の通知が出たら
OPERATION の下の MOD UPDATE を選び、「はい」でダウンロードする。「いいえ」で戻る。完了後にゲームを通常終了すると
更新して再起動する。取り消すにはもう一度 MOD UPDATE を選ぶ。COOP のロビーは先に抜ける。
手で更新する時は、ゲームを閉じ、ゲームのフォルダの AC6VR.exe を新しい物に置き換えて開く。設定、セーブ、
ゲームから取り出したデータは残る。AC6VR.mission.txt も、変更してあれば残る。替わったファイルは、3 回分まで
AC6VRMOD\backup に残す。

外し方
ゲームを終了し、AC6VR.exe で「MOD オフ」を選んでから、AC6VRMOD フォルダと AC6VR.exe を消す。ゲームから取り出した
データも一緒に消える。
（MOD オンのまま消した時は、次に Steam の「プレイ」を押した時に、ゲームのファイルは自動で元に戻る。）MOD 専用のセーブ、
zip、上に書いた記録と一時ファイルは残る。

使用条件
ファンが作った物で、フロム・ソフトウェアやバンダイナムコの公式の MOD ではない。プログラムとソース（source.zip）は
GPL-3.0（LICENSE）。モデルの 9 つのファイルは GPL ではない（licenses\MODELS.txt）。使用した物と元にした物は
THIRD_PARTY.md、その使用条件は licenses フォルダにある。
使用した部品：ReShade（BSD-3-Clause）、me3（MIT または Apache-2.0）、OpenXR loader（Apache-2.0）、
MinHook（BSD-2-Clause）、ELDEN RING の VR MOD のコード（GPL-3.0）。
{hdtex}「AC のテクスチャ」で使う別のプログラム：waifu2x-ncnn-vulkan（MIT。中に ncnn・
{hdtex}glslang・libwebp・dirent）、DirectXTex の texconv（MIT）。
