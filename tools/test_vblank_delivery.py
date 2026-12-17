"""A slow renderer must not keep the game from running (#10).

Compiles run_pending_vblanks() from ps2_kernel.c against a simulated clock in
which fields arrive at 59.94 Hz and a delivery can wait for the renderer.
"""
from pathlib import Path
import subprocess
import tempfile
import unittest

from test_support import compiler_environment

SOURCE = Path(__file__).resolve().parents[1]/'runtime/src/ps2_kernel.c'

HARNESS = r'''
#include <stdio.h>
#include <stdlib.h>
typedef unsigned int u32;
typedef unsigned long long u64;
#define TID_INTR -2
#define pthread_mutex_lock(m) ((void)0)
#define pthread_mutex_unlock(m) ((void)0)
static int ee_lock, in_intr, current_tid, kernel_exit_requested;
static u32 vblank_pending;
static u64 vblank_missed, delivered;
static double now_ms, next_field = 16.683, frame_ms, renderer_free;
static void advance(double to) {
    if (to > now_ms) now_ms = to;
    while (next_field <= now_ms) {
        if (vblank_pending < 4) vblank_pending++; else vblank_missed++;
        next_field += 16.683;
    }
}
static void deliver_vblank(void) {
    if (++delivered > 100000) { puts("STUCK"); exit(0); }
    advance(renderer_free);      /* the last frame is still being shown */
    renderer_free = now_ms + frame_ms;
    advance(now_ms + 0.2);
}
%s
int main(int argc, char **argv) {
    int steps = 0;
    double work = atof(argv[2]);
    u32 backlog = (u32)atoi(argv[3]);
    frame_ms = atof(argv[1]);
    vblank_pending = backlog;
    renderer_free = backlog ? frame_ms : 0;
    while (now_ms < 10000) {     /* the game: wait for a blank, then work */
        while (!run_pending_vblanks(0)) advance(next_field);
        advance(now_ms + work);
        steps++;
    }
    printf("%%d %%llu %%llu\n", steps, delivered, vblank_missed);
    return 0;
}
'''


class VblankDelivery(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        text = SOURCE.read_text(encoding='utf-8')
        start = text.index('static int run_pending_vblanks(int owner) {')
        function = text[start:text.index('\n}', start) + 2]
        compiler, cls.env = compiler_environment()
        cls.tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.tmp.cleanup)
        source = Path(cls.tmp.name)/'delivery.c'
        source.write_text(HARNESS % function, encoding='utf-8')
        cls.exe = Path(cls.tmp.name)/'delivery.exe'
        subprocess.run([compiler, str(source), '-O1', '-o', str(cls.exe)],
                       env=cls.env, check=True)

    def run_game(self, frame_ms, work_ms, backlog=0):
        """(game steps, fields delivered, fields missed) in ten seconds"""
        out = subprocess.run([str(self.exe), str(frame_ms), str(work_ms), str(backlog)],
                             env=self.env, check=True, capture_output=True,
                             text=True, timeout=30).stdout.strip()
        self.assertNotEqual(out, 'STUCK', 'control never returned to the game')
        return tuple(map(int, out.split()))

    def test_fast_renderer_shows_every_field(self):
        steps, delivered, missed = self.run_game(2, 5)
        self.assertGreaterEqual(steps, 598)
        self.assertEqual((delivered, missed), (steps, 0))

    def test_slow_game_frame_still_gets_its_whole_backlog(self):
        steps, delivered, missed = self.run_game(2, 25)
        self.assertEqual(missed, 0)
        self.assertGreaterEqual(delivered, 598)
        self.assertLess(steps, delivered)

    def test_renderer_held_to_the_display(self):
        for frame_ms, at_least in [(16.667, 590), (16.7, 585), (20, 400), (33.4, 290)]:
            with self.subTest(frame_ms=frame_ms):
                steps, _, _ = self.run_game(frame_ms, 3, backlog=4)
                self.assertGreaterEqual(steps, at_least)


if __name__ == '__main__':
    unittest.main()
