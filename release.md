[README](https://github.com/ThirteenAG/MaxPayne3.FusionFix#readme) 

### New menu options

- **BorderlessWindowed**, **SETTINGS -> GRAPHICS -> Borderless window** removes the window borders in windowed mode
- **GamepadIcons**, **SETTINGS -> CONTROLS -> Controller icons** selects the controller icon style (Xbox 360, Xbox One, PS3, PS4, PS5, Nintendo Switch, Steam Deck, Steam Controller)

### New options

> [!NOTE]
> Fusion Fix options are under **Settings -> Plugins -> Fusion Fix**; display, graphics and controls options are on the game's own Display, Graphics and Controls pages. They are saved to `plugins/MaxPayne3.FusionFix.cfg`; older INI files are not read any more. Edit the CFG while the game is closed.

- **SkipIntro**, added an option to skip intro
- **CutsceneSkip**, the skip button skips every cutscene and video, also the ones the game doesn't let you skip
- **HideSkipButton**, added an option to hide ![skip](https://i.imgur.com/vwELI93.png) in cutscenes
- **UnlockSprintLook**, look up and down while sprinting as far as when walking
- **ConsoleSubtitles**, uses the Xbox 360 HD subtitle size and wrapping
- **SubtitlesSizeMultiplier**, subtitle size, 1 is the original size
- **OutlinesSizeMultiplier**, added an option to increase the size of subtitle text outlines
- **ConfineCursor**, keeps the mouse cursor inside the game window while the game is active
- **HudAspectRatioConstraint**, centers the HUD within the chosen aspect ratio; Auto places the HUD at the edges of the screen
- **CustomFOV**, adds up to 45 degrees to the gameplay field of view
- **HDR**, native HDR output with paper white and peak brightness settings; requires an HDR display with Windows HDR on, DirectX 11 and the game's MSAA off
- **ConsoleGamma**, Xbox 360 or PlayStation 3 gamma curve, on every renderer
- **AntiAliasing**, Off, SMAA, TAA, DLAA or FSR, with a sharpness setting. SMAA works on every renderer; TAA, DLAA and FSR require DirectX 11 with the game's MSAA off, DLAA and FSR also the upscalers installed with FusionFixHub
- **DrawDistance**, scales model visibility and level-of-detail distances from 1x (original) to 4x
- **DisableDeviceChangeEvent**, fixes an issue when the game randomly enters pause menu
- **FPSLimit**, limits the frame rate: Unlimited, the refresh rate of the display or 30 to 1000 FPS, in **SETTINGS -> GRAPHICS** right after VSync
- **CheckForUpdates**, off by default: when on, looks up the newest version at fusionfix.io when the game starts
- **LightSyncRGB**, only Logitech hardware is supported, requires Logitech G HUB app

  ![LightSyncRGB](https://github.com/ThirteenAG/MaxPayne3.FusionFix/assets/4904157/64f8da07-eef0-4410-a412-a0d1c0e0f3e0)