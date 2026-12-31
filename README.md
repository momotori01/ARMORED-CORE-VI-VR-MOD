# ARMORED CORE VI VR MOD

Use your **VR motion controllers** to operate the cockpit switches, press the **IGNITION button**, and grip a control stick in each hand.<br>
You can also play in desktop mode without a headset.

By the way, I put the camera in the cockpit because when you switched to cockpit view in *AC3SL*, you were looking out from inside the core. I love that view.<br>
This cockpit interior isn’t part of the official canon at all.

> **Some security software has been reported to flag this mod.** We believe it’s a false positive, which is common with game mods. The [source code](source/) is public, so feel free to check it yourself. Only download `AC6VR.exe` from this page.

> **Co-op is still in testing and may have bugs.**

[Download](#download) · [Features](#features) · [Installation](#installation) · [Controls](#controls) · [Requirements](#requirements) · [Source code](source/)

## Download

**[Download AC6VR.exe · 0.9.10](https://github.com/momotori01/ARMORED-CORE-VI-VR-MOD/releases/download/AC6VR-0.9.10/AC6VR.exe)** · [Release notes and SHA-256](https://github.com/momotori01/ARMORED-CORE-VI-VR-MOD/releases/tag/AC6VR-0.9.10)

**[Browse the 0.9.10 source code](source/)** before running the download. You can inspect the [installer](source/AC6VRMOD/tools/Setup.cs), [launcher](source/AC6VRMOD/tools/Launcher.cs) and [update and bug report code](source/AC6VRMOD/tools/Support.cs), or [check the file’s SHA-256](source/#check-your-download).

You only need `AC6VR.exe`. Use **Check for updates** in the launcher for future releases.

**Updating from the garage** — When an update is available, select **MOD UPDATE** below **OPERATION**. Choose **Yes** to download or **No** to go back. In 0.9.01 and 0.9.02 these buttons are labeled **Y** and **N**. Once the download is ready, quit the game normally. The mod installs the update and restarts the game. Leave your co-op lobby before updating.

## Features

- **Dual control sticks.** Use your VR motion controllers to grip a stick in each hand. Tilt the left stick to move and the right to turn and aim. Squeeze the triggers to fire your arm weapons.
- **Cockpit buttons and switches.** Let go of a stick and reach over to the panel. Tap **COM** with your fingertip to toggle your mic, turn the radio volume dial, or press a **WEAPON PURGE** switch to drop an empty weapon.
- **Manual start-up.** Some missions begin in a dark cockpit. Switch on all eight systems, then press the flashing **IGNITION** button to bring your AC to life. You can turn off **Manual start-up** to get straight into the fight.
- **VR cockpit.** Look around freely with stereo vision and head tracking. You can also fly with a gamepad.
- **4-player co-op.** Open **COOP** in the garage and sortie with up to three Steam friends on the same mod version. Switch on **ALLY TAG** to see their names and AP.
- **Radio voice chat.** Take a hit and your voice breaks up over the radio. When a friend gets shot down, listen for their last scream before static drowns it out and the radio goes silent.
- **Emergency camera and rescue.** When your AC goes down, the cockpit goes dark. A grainy **EMERGENCY CAMERA** feed flickers to life on backup power. Have a friend stay close to your AC for five seconds, then press **IGNITION** to get back in the fight.
- **Camera options.** Switch between the cockpit and the original camera. Keep the horizon level with **Pitch Lock**, or let the view tilt with your AC. You can stay in the pilot's seat during supported cutscenes.
- **Desktop mode.** Pilot your AC from the cockpit on a monitor with a gamepad or keyboard. No headset required.
- **Optional HD textures.** Generate higher-resolution AC textures from your own game files. The full set needs about 14 GB of free space.
- **Works alongside other mods.** **Other mods** is on by default under **More** in `AC6VR.exe`. If your mods aren’t picked up, choose your me3 profile, ModEngine 2 settings or a folder of changed files there. Common mods should work, but I can’t promise every mod will. ReShade and other mods that hook into rendering won’t work. In co-op, everyone needs the same mods.

## Installation

1. Start the game once from Steam, reach the title screen and quit.
2. In Steam, open **Manage → Browse local files**. Put `AC6VR.exe` **next to** the `Game` folder.
3. Open `AC6VR.exe`. Choose **VR** or **Desktop** under **Shown on**, then **Cockpit** under **View**.
4. For VR, start SteamVR and put on your headset. Launch the game from `AC6VR.exe` or Steam.

> **Online play and saves**  
> The mod uses a separate save. With **MOD on**, Steam launches the mod and multiplayer is limited to the mod's own co-op. For official online play, select **MOD off** in `AC6VR.exe` before starting the game.

## Controls

[Control sticks](#control-sticks) · [Left console](#left-console) · [Right console](#right-console) · [Seat and recentering](#seat-and-recentering)

These are the pictures from **VR CONTROLS** in the pause menu. You can also open **Controls** in `AC6VR.exe`.

**Starting your AC**

1. Press the five switches on the [left console](#left-console) and the three on the [right console](#right-console) in any order.
2. When all eight lamps are green, press the flashing **IGNITION** button below the right monitor.
3. Grip both sticks with your wrists in a comfortable position. This sets the neutral angle for each hand.

With a gamepad, press **A** once to let the pilot work the switches. On a keyboard, press **Z**.

### Control sticks

![Left and right cockpit sticks with thumbsticks, face buttons and triggers](docs/controls/GUIDE_STICKS.jpg)

Tilt your wrists to fly. Release a stick to reach for the console. These are the default controls with both sticks mounted.

| Input | Left hand | Right hand |
| --- | --- | --- |
| Tilt the stick | Move | Turn and aim |
| Trigger | Left arm weapon | Right arm weapon |
| Upper button | Left shoulder weapon | Right shoulder weapon |
| Lower button | Quick boost | Jump / ascend |
| Thumbstick up | Scan | Boost |
| Thumbstick down | Repair kit | Access |
| Click the thumbstick | Assault boost | Target assist |

Press both thumbsticks together for **Core Expansion**. Push the right thumbstick left to level your aim.

**Sensitivity.** Each stick has four switches on its base, marked **SENS 1–4**. Flip one up with your index finger or thumb, and the others drop. **4** needs the least tilt for full input and **1** needs the most. On the right stick, **4** also starts responding about 2° sooner. On the left stick, lower settings also widen the range where your AC stops. Keep the stick in that range for 0.3 seconds to stop.

**Prefer thumbsticks?** Press **LEVER DETACH** on the right console and grip each stick to lift it off its mount. Use the left thumbstick to move and the right to aim. Triggers fire arm weapons and grips fire shoulder weapons. Press **LEVER DETACH** again and bring each stick back to its mount to reattach it.

### Left console

![Left console with five start switches, radio controls and weapon purge switches](docs/controls/GUIDE_LEFT.jpg)

| Control | What it does |
| --- | --- |
| GEN · ACS · FCS · ACT · MON | Switch on the generator, attitude control, fire control, joint drives and monitors. |
| COM | Toggle your microphone. Switch it off before taking off your headset if you want to stop transmitting. |
| VOL · MUTE | Turn VOL clockwise to raise your allies' voices. MUTE silences them without muting your microphone. |
| MASTER | Adjust the overall volume during a sortie. The middle position restores normal volume. |
| SYSTEM · REBOOT | SYSTEM opens the pause menu. REBOOT cuts power to your AC while the battle continues. Wait for IGNITION to flash, then press it. |
| IFF OVERRIDE | Allow target lock on allies. Friendly fire is possible even with this switch off. |
| WEAPON PURGE | Press once to discard a weapon immediately. The switch stays down until the next sortie. From front to back, the switches control the right shoulder, left shoulder, right arm and left arm. |

### Right console

![Right console with three start switches, IGNITION, utility buttons and camera settings](docs/controls/GUIDE_RIGHT.jpg)

| Control | What it does |
| --- | --- |
| BATT A · BATT B · MAIN BUS | Switch on both backup batteries and the main circuit. |
| IGNITION | Start your AC when the button flashes. If you go down in co-op, have an ally stay nearby until the reboot gauge reaches 100%. Press IGNITION to restart. |
| ACCESS · REPAIR KIT · AUTO SCAN | Interact with a terminal or door, use one repair kit or toggle repeated scans. |
| LEVER DETACH · ALLY TAG | Detach the control sticks or show your allies' names and AP above their ACs. |
| INV · TRN | Invert pitch or switch between tilting and twisting the stick to turn. |
| STB · DMP · CQC | Adjust stabilization, cockpit vibration damping and arm movement in melee. |
| HED · ARM · LEG · RST | Change which parts of your AC you see. RST restores all eight panel settings to their defaults. |
| PITCH LOCK | Push the lever down to keep your view level, or lift it to tilt with the cockpit. |
| ARM TRACE | Let your AC's arms follow your hands. Weapons are locked while this is active. |

### Seat and recentering

![Pilot seat with the striped pause ring and the seat position lever](docs/controls/GUIDE_SEAT.jpg)

- **Recenter.** Face forward and hold the right thumbstick to the right for **3 seconds**. The controller vibrates during the hold. Let the stick return to center before repeating. You can also press **F1** or briefly grip and release the striped lever beside the seat.
- **Seat position.** Grip the seat lever and move your hand down to sit higher, or back to sit farther forward. Release it to keep the new position.
- **Stick spacing.** Push the round-knobbed lever below the center display forward. Grip either stick and move it sideways to adjust its position. Pull the lever back to finish.
- **See-through display.** Press the **DISPLAY / SEE-THROUGH** button below the center display to see outside through it. Press it again to go back.
- **Pause.** Pull up the striped ring beside the seat. Pull it again to resume.

## Requirements

- Steam edition of ARMORED CORE VI, game version **1.09** (regulation **1.09.1**).
- Windows 10 or 11 (64-bit).
- For VR, an OpenXR headset and SteamVR. Use motion controllers to operate the cockpit by hand, or play with a gamepad.

## Notes

This is an unofficial fan-made mod. You need your own copy of the game. No original game files are included.

I used [EldenringVR](https://github.com/IlyaMez/EldenringVR) as a reference for VR support. Thanks to Ilya Mezerowsky and to the artists behind the cockpit and pilot assets.

---

I made this mod for myself and my friends. I used AI to make it, and I can't read code myself.

I'm sharing it as is. I can't promise support or long-term updates.

If you fix a bug, feel free to share your version under the applicable licenses. I'd love to try it.
