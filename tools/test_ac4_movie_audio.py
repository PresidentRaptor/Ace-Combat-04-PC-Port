"""Movie sound (#5): the AutoDMA ring must follow the game's clock.

Runs the real SOUND.IRX stream code against a simulated movie player.  The
player refills the half of the ring that is not playing, once a field, the way
the game does.  Every stereo frame carries a running count, so audio that plays
twice or is skipped shows up as a break in the count.

The old path let the audio device read the ring directly.  With the game behind
real time, or a device that asks for big blocks, it read halves the player had
not refilled yet.  The new path reads the ring once a field and queues it for
the device, so the count never breaks: a game that falls behind gives silence
instead.
"""
from pathlib import Path
import subprocess
import tempfile
from test_support import compiler_environment

root = Path(__file__).resolve().parents[1]
source = (root / 'runtime/src/ps2_hle_ac4.c').read_text()
start = source.index('#define SND_REPLY_TRANS')
end = source.index('/* The tone attributes', start)
prelude = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#define PS2_IOP_RAM_SIZE (2u << 20)
#define PS2_IOP_RAM_BASE 0x1c000000u
static u8 ram[PS2_IOP_RAM_SIZE];
static int audio_on = 1;
static void ps2_log(const char *fmt, ...) { (void)fmt; }
static u16 ps2_r16(u32 a) { u16 v; memcpy(&v, ram + (a & (PS2_IOP_RAM_SIZE-1)), 2); return v; }
static void ps2_w8(u32 a, u8 v) { ram[a & (PS2_IOP_RAM_SIZE-1)] = v; }
static int ps2_audio_running(void) { return audio_on; }
static void ps2_spu2_write(u32 dst, u32 src, u32 size) { (void)dst; (void)src; (void)size; }
'''
test = r'''
#define RING_SRC   0x80000u
#define RING_BYTES 16384u                 /* 4096 stereo frames */
#define RING_FRAMES (RING_BYTES / 4u)

static u32 content;                       /* next frame number the player writes */

/* write ring frames [from, from+n) with the next frame numbers */
static void player_write(u32 from, u32 n) {
    for (u32 s = from; s < from + n; s++) {
        u32 pair = s / 256u, i = s % 256u;
        u32 a = RING_SRC + pair * 1024u + i * 2u;
        s16 v = (s16)(content % 30000u + 1u);
        memcpy(ram + a, &v, 2);
        memcpy(ram + a + 512u, &v, 2);
        content++;
    }
}

/* Simulate `seconds` of real time.  Fields come every 800.8 device frames;
   `keep` of every 5 reach the game (the rest are dropped, as on a slow PC).
   The device takes `chunk` frames at a time.  Returns breaks in the count. */
static int run(int old_path, int keep, u32 chunk, double seconds, u32 *gaps_out) {
    static s16 out[8192 * 2];
    u32 played_halves = 0, last_result;
    s32 prev = -1;
    int breaks = 0;
    u64 field = 0;
    double next_field = 800.8, t = 0.0;    /* t: the device's next request */
    memset(&snd, 0, sizeof snd);
    snd.seq_req = snd.seq_done = 1;
    snd.vol_l = snd.vol_r = 0x8000;       /* unity, so samples come out exact */
    snd_field_acc = 0;
    snd_prime_frames = 2u * SND_FIELD_FRAMES;
    snd_fifo_gaps = snd_fifo_trimmed = 0;
    content = 0;
    player_write(0, RING_FRAMES);         /* the player primes both halves */
    snd_transfer(RING_SRC, 0, RING_BYTES, 2);
    last_result = snd.result;
    while (t < seconds * 48000.0) {
        /* the device's next request comes before or after the next field */
        if (next_field <= t) {
            next_field += 800.8;
            field++;
            if ((field % 5u) < (u64)keep) {
                if (!old_path) ps2_ac4_field_tick();
                /* the game's per-field sound RPC: refill the half not playing */
                if (snd.result != last_result) {
                    last_result = snd.result;
                    player_write(last_result ? 0u : RING_FRAMES / 2u, RING_FRAMES / 2u);
                    played_halves++;
                }
            }
            continue;
        }
        memset(out, 0, chunk * 4u);
        if (old_path) snd_run(out, chunk);
        else ps2_ac4_snd_mix(out, chunk);
        for (u32 k = 0; k < chunk; k++) {
            s16 v = out[2 * k];
            assert(v == out[2 * k + 1]);
            if (!v) continue;             /* silence while the queue refills */
            if (prev >= 0 && v != (prev % 30000) + 1) breaks++;
            prev = v;
        }
        t += chunk;
    }
    if (gaps_out) *gaps_out = (u32)snd_fifo_gaps;
    if (!old_path) assert(played_halves > 0);
    return breaks;
}

int main(void) {
    u32 gaps;
    /* the old path breaks the movie sound: big device blocks, or a game at 60% */
    assert(run(1, 5, 4096, 20.0, NULL) > 50);
    assert(run(1, 3, 512, 20.0, NULL) > 10);
    /* the new path never repeats or skips, at full speed or behind */
    assert(run(0, 5, 512, 20.0, &gaps) == 0); assert(gaps == 0 && !snd_fifo_trimmed);
    assert(run(0, 5, 4096, 20.0, &gaps) == 0); assert(gaps == 0 && !snd_fifo_trimmed);
    assert(run(0, 4, 512, 20.0, &gaps) == 0); assert(gaps > 0);
    assert(run(0, 4, 4096, 20.0, &gaps) == 0);
    assert(run(0, 3, 1024, 20.0, &gaps) == 0);
    /* with no audio device the stream still advances, one field at a time */
    audio_on = 0;
    memset(&snd, 0, sizeof snd);
    snd.vol_l = snd.vol_r = 0x8000;
    snd_transfer(RING_SRC, 0, RING_BYTES, 2);
    snd_field_acc = 0;
    for (int f = 0; f < 5; f++) ps2_ac4_field_tick();
    assert(snd.sample == 4004u && snd_fifo_level() == 0);
    puts("PASS: movie sound follows the game's clock; no repeats or skips when the game runs behind or the device takes big blocks");
    return 0;
}
'''
compiler, env = compiler_environment()
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    (tmp/'test.c').write_text(prelude + source[start:end] + test)
    subprocess.run([compiler, '-std=gnu2x', '-O2', str(tmp/'test.c'),
                    '-o', str(tmp/'test.exe'), '-lpthread'], check=True, env=env)
    subprocess.run([str(tmp/'test.exe')], check=True, env=env)
