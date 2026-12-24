# Startup audio and downward-view follow-up

## Startup audio

A scripted 40-second startup (Start at fields 1500 and 1800) reproduced stale
VAG queue entries when menu music begins. These included nine sound-bank staging
transfers, 67584..196608 bytes, roughly 1500..1780 fields old. Their addresses
had subsequently been overwritten in IOP RAM. The records held addresses,
not owned copies, so playback could decode unrelated bank data or repeat newer
data.

Every new IOP read now invalidates queued descriptions whose byte ranges
overlap it, including active references. A stream ignores transfers larger
than one ring buffer. Disjoint refills keep their original order. The corrected
startup queues only the current 131072-byte music buffer, age one field, and
reports zero stream underruns. Tests cover this sequence, partial overlaps,
oversized transfers, active-reference invalidation, final-block draining,
stereo routing and volume.

Waveforms were captured through SDL's dummy audio driver, avoiding playback
through the speakers. On 2026-10-14 the user confirmed normal startup audio
through the normal playback device.

Normal shutdown stops the audio callback before video teardown and final
`_exit`, also finalizing diagnostic WAV headers. Optional `PS2_AUDIO_WAV=PATH`
plus `PS2_AUDIO_STEMS=1` writes cumulative stereo 48-kHz signed-16 raw taps:
`.spu2.s16` after SPU2, `.vag.s16` after adding VAG, `.adma.s16` after adding
AutoDMA. Local game audio is excluded from Git. `PS2_AC4_AUDIO_TRACE=1` reports
queued metadata at stream begin; `PS2_SPU2_TRACE=1` also reports keyed voices.

## Movie sound pacing (#5)

Movies stream 16-bit PCM through the core 0 data input (AutoDMA): the game fills
one half of an IOP ring while the other half plays, and learns which half is
playing from the sound driver's reply once a field. The ring used to be read by
the audio callback on the device's clock. When the game ran behind real time
(dropped fields), or the device asked for a block larger than a half, the read
position passed the half the game had not refilled yet. Old audio played again
and new audio was cut short, which sounded like fast-forward.

`ps2_ac4_field_tick` now reads 800.8 frames of the ring (48000 / 59.94) at each
delivered field, on the game's thread, into a queue of up to 16384 frames. The
callback plays from the queue once it holds two fields, or the device's block
plus one field. If the game falls behind, the device gets silence and the queue
fills again before playing; a queue far ahead after a stall is trimmed. The
shutdown report logs both counts. `tools/test_ac4_movie_audio.py` simulates the
movie player and shows the old path repeating audio while the new one never
repeats or skips.

That alone did not stop the skipping in the intro. ryriboltti traced the real
cause with `PS2_TRACE_MPEG=1`: in 30 s the movie player loaded 27 blocks holding
54 s of sound. The movie tick at 002141E8 decodes one picture per call and the
game sets no limit of its own, so on a PC the video ran about 1.8 times too fast,
and the player reloaded a block buffer while its sound was still playing. The
entry hook `ps2_ac4_movie_tick` (in `config/ac4/hooks.json`) now holds that tick
to one picture every two fields, the 30 fps in the movie headers, while AutoDMA
sound is streaming. Its deadline advances from the last one, so a slow picture is
made up, and the wait is bounded so a missing field can't hang the game. Their
test showed 5976 pictures over 199.4 s (29.97 fps), no dropped fields and no
queue gaps, and the skipping was gone. The shutdown report logs how many pictures
were held.

## Downward-view 4:3 remnants

The dive capture exposed a Z-zero PSMT8H haze/alpha-feedback sprite treated as
UI. Its first strip covers x0..44, y181.25..448.5 in a 512x448 framebuffer.
Its target lookup falls back to VRAM, so it lacks the direct render-target
binding that normally excludes feedback from layout changes. The widescreen
UI transform squeezed its coverage toward the center.

High-plane indexed framebuffer formats (PSMT8H, PSMT4HL and PSMT4HH), shuffle,
index-target and depth-copy passes now retain screen coverage. A test exercises
the recorded strip without a direct target binding. The corrected dive replay
changes the affected left-hand haze region and no longer transforms that pass
as UI. This is separate from the viewport black-bar guard and working seeker
diamond source-cell rule.

On 2026-10-14 the user also confirmed that looking down in chase view is
correct in normal play.
