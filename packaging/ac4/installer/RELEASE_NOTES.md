# Ace Combat 04 PC Port 2.2.5 Beta

This public beta fixes a black screen at launch on some PCs, such as laptops
with two graphics cards, and the slow motion over Mission 01's large island. It
also reports graphics failures more clearly and changes how the installer is
built to reduce antivirus false alarms. Download **Ace-Combat-04-PC-Port-2.2.5-beta-Setup.exe** and select
your unmodified USA ISO (SLUS-20152). Setup verifies the executable inside the
disc, creates the game folder, imports the ISO and local memory image, and offers
a desktop shortcut. No ISO or extracted game assets are included in the download.

## Requirements and installation

- Windows 10/11 x64, .NET Framework 4.8 and a Vulkan 1.3 GPU/driver.
- Your own uncompressed USA ISO and about 4 GB of free disk space.
- An empty destination folder. The default is under your user's Local AppData
  folder; administrator access and build tools are not required.
- Leave **Create a desktop shortcut** selected to add the game to your desktop.
  Start it through that shortcut or `Ace Combat 04.exe` in the game folder.
- For an update, install into a new folder and copy your existing `saves/` folder.

The installer is unsigned. SHA256SUMS.txt identifies the exact uploaded build;
it does not provide a publisher signature.

## Changes since 2.2.4 Beta

- Fixed a black screen at launch on some PCs, often laptops with two graphics
  cards ([#10](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/issues/10)).
  When the display could not show frames quite as fast as the game produced them,
  the game froze before its first picture. It now keeps running.
  If you still get a black screen, please attach `last-play.log` from the game
  folder to that issue.
- Mission 01 no longer drops into slow motion in the cockpit and chase views when
  the large island is on screen
  ([#9](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/issues/9)).
  The picture is unchanged.
- If the graphics card stops drawing, the game now shows an error message and closes
  instead of leaving a black window. The log also records more detail about the
  graphics card and when the first frame was shown.
- The installer is built differently to reduce antivirus false positives
  ([#7](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/issues/7),
  [#11](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/issues/11)). Some
  antivirus programs may still warn about it because it is unsigned. The download
  is larger because its contents are no longer compressed. See
  [antivirus warnings](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/blob/main/docs/antivirus.md).

## Included fixes and defaults

- AC4 widescreen camera and configurable HUD placement, with target diamonds
  aligned to their target boxes.
- Corrected hangar selection guides, objectives-screen scan clipping and
  downward chase-view framebuffer effects.
- Startup audio staging-buffer fix, confirmed in normal play.
- High/3x rendering, UI smoothing and FXAA enabled; original game textures.
- Original 04 application icon, bundled shaders/DLLs, and project/third-party licenses.
- AC4 mod API naming with legacy compatibility aliases.

## Validation and coverage

Tests reject incorrect/modified disc executables, compare the generated memory
image with the recompiler's output, verify an exact ISO copy and shortcut target,
and exercise cancellation cleanup and protection of existing folders. The
installed runtime passes a 180-field ISO startup smoke test without using the
development data directory. Widescreen, audio and patch regression checks pass.

Mission 01 has been completed in live play. The full campaign is not yet
validated, so this release is marked as a beta/prerelease. F4 opens settings.
For a report, run DIAGNOSTICS.bat and provide the log, mission, camera and settings.
