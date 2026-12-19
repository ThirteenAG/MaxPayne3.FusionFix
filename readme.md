[![Actions Status: Release](https://github.com/ThirteenAG/MaxPayne3.FusionFix/actions/workflows/msvc_x86.yml/badge.svg)](https://github.com/ThirteenAG/MaxPayne3.FusionFix/actions)

<p align="center">
  <a href="https://github.com/ThirteenAG/MaxPayne3.FusionFix" target="_blank"><img width="600" src="https://github.com/user-attachments/assets/6b150869-9e5c-4463-aeb8-18a1d19076b0"></a>
  <br />
  <a href="https://patreon.fusionfix.io/" target="_blank"><picture><source media="(max-width: 768px) and (prefers-color-scheme: dark)" srcset="https://fusionfix.io/credits/supporters.svg?theme=dark&layout=mobile"><source media="(max-width: 768px)" srcset="https://fusionfix.io/credits/supporters.svg?layout=mobile"><source media="(prefers-color-scheme: dark)" srcset="https://fusionfix.io/credits/supporters.svg?theme=dark"><img width="100%" src="https://fusionfix.io/credits/supporters.svg"></picture></a>
  <br />
  <a href="https://github.com/sponsors/ThirteenAG"><picture><source media="(prefers-color-scheme: dark)" srcset="https://thirteenag.github.io/img/buttons/github-dark.svg"><img src="https://thirteenag.github.io/img/buttons/github.svg" width="250"></picture></a>
  <a href="https://ko-fi.com/thirteenag"><picture><source media="(prefers-color-scheme: dark)" srcset="https://thirteenag.github.io/img/buttons/kofi-dark.svg"><img src="https://thirteenag.github.io/img/buttons/kofi.svg" width="250"></picture></a>
  <a href="https://paypal.me/SergeyP13"><picture><source media="(prefers-color-scheme: dark)" srcset="https://thirteenag.github.io/img/buttons/paypal-dark.svg"><img src="https://thirteenag.github.io/img/buttons/paypal.svg" width="250"></picture></a>
  <a href="https://www.patreon.com/ThirteenAG"><picture><source media="(prefers-color-scheme: dark)" srcset="https://thirteenag.github.io/img/buttons/patreon-dark.svg"><img src="https://thirteenag.github.io/img/buttons/patreon.svg" width="250"></picture></a>
  <a href="https://boosty.to/thirteenag"><picture><source media="(prefers-color-scheme: dark)" srcset="https://thirteenag.github.io/img/buttons/boosty-dark.svg"><img src="https://thirteenag.github.io/img/buttons/boosty.svg" width="250"></picture></a><br><br>
  <a href="https://discord.gg/2ckFCS572Z" target="_blank"><img width="50" src="https://raw.githubusercontent.com/ThirteenAG/GTAIV.EFLC.FusionFix/refs/heads/master/installer/discord.svg"></a>
  &nbsp;&nbsp;&nbsp;
  <a href="https://t.me/fusionfix" target="_blank"><img width="50" src="https://raw.githubusercontent.com/ThirteenAG/GTAIV.EFLC.FusionFix/refs/heads/master/installer/telegram.svg"></a>
  &nbsp;&nbsp;&nbsp;
  <a href="https://www.youtube.com/@FusionFix10" target="_blank"><img width="50" src="https://raw.githubusercontent.com/ThirteenAG/GTAIV.EFLC.FusionFix/refs/heads/master/installer/youtube.svg"></a>
  &nbsp;&nbsp;&nbsp;
  <a href="https://x.com/fusionfix10" target="_blank"><img width="50" src="https://raw.githubusercontent.com/ThirteenAG/GTAIV.EFLC.FusionFix/refs/heads/master/installer/x.svg"></a>
  &nbsp;&nbsp;&nbsp;
</p>

This projects aims to add new features and fix some issues in Max Payne 3. Also available for [GTA IV: The Complete Edition](https://github.com/ThirteenAG/GTAIV.EFLC.FusionFix#readme).

<p align="center">
  <img src="https://github.com/ThirteenAG/MaxPayne3.FusionFix/assets/4904157/e0cdd907-f554-4685-93f7-17183237fe56">
</p>

## Installation:

> [!NOTE]
> Install Max Payne 3: The Complete Edition (v1.0.0.255 and above required)
>
> **Download**: [MaxPayne3.FusionFix](https://github.com/ThirteenAG/MaxPayne3.FusionFix/releases/latest/download/MaxPayne3.FusionFix.zip)
>
> Unpack content of the archive to your **Max Payne 3** root directory.

> [!WARNING]
> Non-Windows users (Proton/Wine) need to perform a [DLL override](https://cookieplmonster.github.io/setup-instructions/#proton-wine).

> [!IMPORTANT]
> This fix was tested only with latest official update and latest [ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest/download/Ultimate-ASI-Loader.zip) (included in the archive).

---

### New menu options

Fusion Fix options are available under **Settings -> Plugins -> Fusion Fix**; the Plugins row comes right after Graphics. Display, graphics and controls options are added to the game's own **Display**, **Graphics** and **Controls** pages instead. The Fusion Fix page starts with a **Preset** selector (Vanilla, Recommended, Enhanced) and **Apply Preset**, which asks for a confirmation; **Restore Defaults** resets the page's settings.

FOV, subtitle size, outline size, draw distance, anti-aliasing sharpness and the HDR brightness settings use sliders. The SMAA edge view (`AntiAliasing = 2`) and SkipIntelVendorChecks are not in the menu, set them in the CFG or an editor. Changes save automatically to `plugins/MaxPayne3.FusionFix.cfg`, which is written in full with a comment for every setting when it's missing. Older INI files are not read any more. Edit the CFG while the game is closed.

Menu labels and descriptions follow the game language in all ten supported languages. Settings are described with [ASI Settings](https://github.com/ThirteenAG/FusionFixUtils/tree/main/asi_settings), so editors such as FusionFixHub can change them too, and other plugins with a description, such as Fusion Rain Droplets, get their own pages after Fusion Fix's. See [docs/settings.md](docs/settings.md).

### New options

> [!NOTE]
> Use the settings menus to change options while playing. SkipIntro takes effect on the next launch.

- **SkipIntro**, added an option to skip intro
- **CutsceneSkip**, the skip button skips every cutscene and video, also the ones the game doesn't let you skip. Their last seconds still play, so the story continues just as after watching them
- **HideSkipButton**, added an option to hide ![skip](https://i.imgur.com/vwELI93.png) in cutscenes
- **UnlockSprintLook**, look up and down while sprinting as far as when walking, instead of the camera staying level
- **ConsoleSubtitles**, uses the Xbox 360 HD subtitle size and wrapping
- **SubtitlesSizeMultiplier**, subtitle size, 1 is the original size
- **OutlinesSizeMultiplier**, added an option to increase the size of subtitle text outlines
- **BorderlessWindowed**, removes the window borders in windowed mode, in **SETTINGS -> GRAPHICS**
- **ConfineCursor**, keeps the mouse cursor inside the game window while the game is active
- **GamepadIcons**, controller button icons: Xbox 360, Xbox One, PlayStation 3, PlayStation 4, PlayStation 5, Nintendo Switch, Steam Deck or Steam Controller
- **HudAspectRatioConstraint**, centers the HUD within the chosen aspect ratio; Auto places the HUD at the edges of the screen
- **CustomFOV**, adds up to 45 degrees to the gameplay field of view
- **HDR**, native HDR output with **HDRPaperWhite** (brightness of white and the interface) and **HDRPeakBrightness** (set to your display's peak brightness). Requires an HDR display with Windows HDR on, DirectX 11 and the game's MSAA off
- **DisableDeviceChangeEvent**, fixes an issue when the game randomly enters pause menu
- **LightSyncRGB**, only Logitech hardware is supported, requires Logitech G HUB app

  ![LightSyncRGB](https://github.com/ThirteenAG/MaxPayne3.FusionFix/assets/4904157/64f8da07-eef0-4410-a412-a0d1c0e0f3e0)

  [**Watch full clip on YouTube**](https://youtu.be/-gucoqZh0mI)

- **ConsoleGamma**, emulates the gamma curve of the console versions, 1 is the Xbox 360 preset, 2 is the PlayStation 3 preset. Works on every renderer the game supports (DirectX 9, 10, 10.1 and 11), the preset can be switched at any time
- **AntiAliasing**, Off, SMAA, TAA, DLAA or FSR. SMAA works on every renderer. TAA, DLAA and FSR require DirectX 11 with the game's MSAA off; DLAA and FSR also require the upscalers installed with FusionFixHub. **AntiAliasingSharpness** sharpens the image after TAA, DLAA or FSR
- **DrawDistance**, scales model visibility and level-of-detail distances from 1x (original) to 4x
- **FPSLimit**, limits the frame rate: Unlimited, the refresh rate of the display or 30 to 1000 FPS, in **SETTINGS -> GRAPHICS** right after VSync
- **CheckForUpdates**, off by default: when on, looks up the newest version at fusionfix.io when the game starts and tells you in the game; with FusionFixHub in the game folder, its update page opens when you close the game

High polling-rate mouse movement uses the full accumulated input each frame, preserving sensitivity without an extra wrapper, and the mouse turns the camera at the same speed at every frame rate.

At high frame rates, the camera's blend into and out of ragdoll (such as the camera shake when landing from a shootdodge) and water physics and effects (helicopter downwash, buoyancy, boat and swim ripples) work as they do at 30 FPS.

The game no longer crashes after the opening of a new game when the profile is signed in but offline, or when a leaderboard record has ten or more digits. Intel graphics can use DirectX 10 and 11, which the game otherwise only allows DirectX 9 on.

The ending cutscene of chapter 10 (the bus depot) loads all of its characters in time, the garage panel in a cutscene of that chapter slides as on console, and changing graphics settings no longer starts the water over. Options that can't be changed with the current settings are greyed out in the menus.

Many walls, floors and props no longer look blocky up close with Texture Quality at Very High: their largest texture is the next smaller one with every pixel doubled, so the smaller one is used and smoothed normally.

Blood spray in the kill camera is as dense with DirectX 10 and 11 as with DirectX 9; most of it was missing there.

# Building

Run `premake5.bat` to generate the Visual Studio solution in `build`, then build it.

To deploy to your game automatically after each build, create a `.env` file in the repository root pointing `MAX_PAYNE_3_DIR` at the folder containing `MaxPayne3.exe`, then run `premake5.bat` again, for example:

    MAX_PAYNE_3_DIR=C:\Program Files (x86)\Steam\steamapps\common\Max Payne 3\Max Payne 3

The build then copies the built `MaxPayne3.FusionFix.asi` into the `plugins` folder of that game folder and debugging launches `MaxPayne3.exe` from there. The `.env` file is ignored by git, only a plugin that is already installed is replaced, and without the file nothing is copied.

## Shaders

Shader replacements fix Bink video filtering and chroma alignment, restore the scope mask for chromatic fringing with MSAA, and correct directional motion-blur normalization so it preserves image brightness. The MSAA correction covers DirectX 10.1 and 11 at 2×, 4× and 8×, including stereo, zoom, heat-haze, kill-flash and multiplayer variants.

The complete unmodified Max Payne 3 shader set lives in the separate [MaxPayne3.FusionShaders](https://github.com/ThirteenAG/MaxPayne3.FusionShaders) repository, laid out like [GTA IV FusionShaders](https://github.com/Parallellines0451/GTAIV.EFLC.FusionShaders): one `<container>.fxc.xml` per RAGE effect and one HLSL file per shader in a sibling `<container>` folder.

[shaders/fixedshaders](shaders/fixedshaders) holds only the shaders FusionFix changes, in the same XML + HLSL layout. Copy a container from MaxPayne3.FusionShaders into `fixedshaders`, edit its HLSL, and run:

```
buildshaders.bat
```

The compiler is the separate premake project [tools/ShaderTool](tools/ShaderTool); `buildshaders.bat` compiles only `fixedshaders` into `data/update/common/shaders`, which is generated and git-ignored. CI builds the tool with MSBuild, runs the same script, and packages the resulting shaders. The first build fills `build/shadertool/hlsl-cache`; later builds only recompile shaders whose content changed.

# Contributing

If you have an idea for a fix, add a module with its implementation to [source](https://github.com/ThirteenAG/MaxPayne3.FusionFix/tree/main/source) directory and open a pull request. See [contributing.ixx](https://github.com/ThirteenAG/MaxPayne3.FusionFix/blob/main/source/contributing.ixx) for reference.

# Reporting issues

If you've encountered an issue, report it [here](https://github.com/ThirteenAG/MaxPayne3.FusionFix/issues).
