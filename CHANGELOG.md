# Change history

## Unreleased

- Movie sound no longer skips and repeats in the intro and story cutscenes (#5). It was read by
  the audio device on the PC's clock, so when the game fell behind real time, or the device
  asked for a large block at once, playback ran into the part the game had not refilled yet. It
  is now read once a field on the game's clock and queued for the device, as on the console.
  A game that falls behind gives a short silence instead, and the log counts these waits.
- Movies play at their own 30 frames a second while their sound is streaming (#5). The game's
  movie tick decodes one picture per call with no limit of its own, and on a PC that often fit
  in one field, so the video ran about 1.8 times too fast and loaded new movie blocks over sound
  that had not played yet. An entry hook now holds it to one picture every two fields. Found and
  tested on Windows with a Radeon RX 9070 XT by ryriboltti.

## 2.2.5 Beta

[Release and installer](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/releases/tag/v2.2.5-beta)

- No more black screen at launch when frames reach the display slightly slower than the game
  makes them (#10): the vertical-blank loop delivered blanks until none were waiting, so it never
  returned to the game. It now delivers those already waiting, keeps one late blank and counts
  the rest as missed.
- Fewer antivirus false positives on the installer (#7, #11): its embedded runtime
  is stored uncompressed so scanners can inspect it, the desktop shortcut uses the
  shell's IShellLinkW interface instead of `WScript.Shell` scripting, and `ac4.exe`,
  the launcher and setup carry full version information. The installer is larger.
- Private vulnerability reports go through the Security tab's Report a vulnerability
  form. See [antivirus and VirusTotal warnings](docs/antivirus.md).
- A GPU that stops drawing (device lost, or a hang where no frame reaches the window for 15
  seconds) no longer leaves a black window with the game running behind it: the log names
  the failing step and the GPU, an error message is shown and the game exits (#10).
- The log records the GPU's vendor, device id and driver version, and when the first frame
  reached the screen, so black-screen reports can be told apart (#10).
- Mission 01 no longer drops into slow motion in the cockpit and chase views with the large
  island on screen (#9). The game's VU1 microprograms are now compiled into the build instead
  of interpreted, and 8-bit texture uploads and decodes work a block at a time. The picture is
  unchanged.
- `PS2_GAME_TIMINGS=<csv>` logs the work in each game frame and how many fields it took.

## 2.2.4 Beta

[Release and installer](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/releases/tag/v2.2.4-beta)

- The app, launcher and installer use an original blue "04" icon instead of a redrawn ISAF
  emblem, so the project ships no artwork from the game (#12). Editable source:
  `runtime/ac4-icon.svg`.

## 2.2.3 Beta

[Release and installer](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/releases/tag/v2.2.3-beta)

- The renderer checks every GPU (Vulkan 1.3, dynamic rendering, synchronization2, dual-source
  blending, swapchain, a queue that can draw to the window), prefers a usable discrete one and
  falls back to any usable one; each GPU is logged. `PS2_GPU=<n>` forces one (#6).
- A failed graphics start shows an error and exits instead of running headless (#6).

## 2.2.2 Beta

[Release and installer](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/releases/tag/v2.2.2-beta)

- Anisotropic filtering no longer corrupts textures on some GPUs (AMD): texture gradients
  are taken before any pixel is discarded, its reach stays inside clamped texture regions,
  and the final picture and render targets are never anisotropically filtered (#4).
- The swapchain is rebuilt only when the window size really changes; drivers that report
  it as suboptimal on every frame no longer force a GPU wait per frame, a likely cause of
  picture and audio stutter on AMD (#5). Rebuilds are now logged.

## 2.2.1 Beta

[Release and installer](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/releases/tag/v2.2.1-beta)

- Updated the Windows installer from current `main`; player packages use the EXE launcher.
- Added visual regression checks, frame-timing analysis and opt-in runtime profiling tools.
- Retains the 2.2.0 rendering/audio fixes, ISO import, clean settings and license notices.
- Full campaign validation remains incomplete; this is a public beta.


- Organized developer documentation under `docs/` and removed retired experiments.
- Added contribution, conduct, security and support guidance, issue/PR templates,
  a compatibility checklist and game-data-free source checks for CI.

## 2.2.0 Beta

[Release and installer](https://github.com/PresidentRaptor/Ace-Combat-04-PC-Port/releases/tag/v2.2.0-beta)
— tagged commit `acb3843`.

- Windows folder-based installer verifies the USA executable inside the user's
  ISO, imports the disc, generates its memory image locally and offers a desktop shortcut.
- Included runtime DLLs/shaders, clean High/3x defaults, widescreen, FXAA and UI smoothing.
- Includes target-diamond, hangar-guide, objectives-scan, downward-view and startup-audio fixes.
- Uses AC4 mod API names with legacy compatibility aliases.
- Installer and SHA-256 checksums published without ISO or extracted game data.
- Mission 01 completed in live play; full campaign coverage remains incomplete.

The earlier AC5 version tags belong to the upstream project's history, not AC4
releases. Detailed implementation evidence is retained in the [development notes](docs/README.md).
