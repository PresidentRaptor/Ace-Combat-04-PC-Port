#include "ps2_runtime.h"
#include "ps2_hook.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#define HOOK_MAX_CHAIN   8
#define STUB_BYTES       16
#define STUB_POOL_BYTES  (64u * 1024u)
#define HOOK_MAX_SITES   (STUB_POOL_BYTES / STUB_BYTES)

typedef struct {
    ps2_hook_fn fn;
    void *user;
    int priority;
    int handle;
    const char *owner;
} hook_entry;

typedef struct {
    u32 guest;
    u8 *host;
    u8 *stub;
    int patched;
    hook_entry before[HOOK_MAX_CHAIN], after[HOOK_MAX_CHAIN];
    unsigned nbefore, nafter;
    ps2_hook_fn replacement;
    void *replacement_user;
    int replacement_priority, replacement_handle;
    const char *replacement_owner;
    u64 calls, declined, after_skipped;
} hook_site;

static hook_site *sites;
static unsigned nsites;
static u8 *stub_pool;
static unsigned stub_used;
static int hook_state;

typedef struct {
    u32 from, to;
    ps2_fn original;
    int priority, handle;
    const char *owner;
} redirect;
static redirect *redirects;
static unsigned nredirects, credirects;

static int next_handle = 1;

#if defined(_WIN32) && defined(__x86_64__)
__asm__(
    ".text\n"
    ".globl ps2_hook_thunk\n"
    "ps2_hook_thunk:\n"
    "    pushq %rcx\n"
    "    subq  $0x20, %rsp\n"
    "    movq  %rcx, %rdx\n"
    "    movl  %r10d, %ecx\n"
    "    call  ps2_hook_enter\n"
    "    addq  $0x20, %rsp\n"
    "    popq  %rcx\n"
    "    testq %rax, %rax\n"
    "    jz    1f\n"
    "    jmpq  *%rax\n"
    "1:  ret\n");
void ps2_hook_thunk(void);
#define HOOK_SUPPORTED 1
#else
#define HOOK_SUPPORTED 0
#endif

typedef struct hook_frame {
    const struct hook_frame *prev;
    u32 args[8];
    u32 sp;
} hook_frame;

static __thread const hook_frame *cur_frame;
static __thread unsigned call_depth;

void *ps2_hook_enter(u32 id, ps2_ctx *ctx);
void *ps2_hook_enter(u32 id, ps2_ctx *ctx) {
    hook_site *s = &sites[id];
    hook_entry chain[HOOK_MAX_CHAIN];
    unsigned n = s->nbefore;
    ps2_hook_fn rep;
    void *rep_user;
    s->calls++;
    if (n) {
        memcpy(chain, s->before, n * sizeof *chain);
        for (unsigned i = 0; i < n; i++) chain[i].fn(ctx, chain[i].user);
    }
    rep = s->replacement;
    rep_user = s->replacement_user;
    n = s->nafter;
    if (!n || call_depth >= HOOK_MAX_CALL_DEPTH) {
        if (n) s->after_skipped++;
        if (rep) {
            if (rep(ctx, rep_user)) return NULL;
            s->declined++;
        }
        return s->host + 8;
    }
    {
        hook_frame fr;
        memcpy(chain, s->after, n * sizeof *chain);
        for (int i = 0; i < 8; i++)
            fr.args[i] = ctx->r[i < 4 ? 4 + i : 8 + (i - 4)].uw[0];
        fr.sp = ctx->r[29].uw[0];
        fr.prev = cur_frame;
        call_depth++;
        if (!rep || !rep(ctx, rep_user)) {
            if (rep) s->declined++;
            ((ps2_fn)(void *)(s->host + 8))(ctx);
        }
        cur_frame = &fr;
        for (unsigned i = 0; i < n; i++) chain[i].fn(ctx, chain[i].user);
        cur_frame = fr.prev;
        call_depth--;
    }
    return NULL;
}

u32 ps2_hook_entry_arg(int n, int *ok) {
    const hook_frame *f = cur_frame;
    if (!f || n < 0) {
        if (ok) *ok = 0;
        return 0;
    }
    if (ok) *ok = 1;
    if (n < 8) return f->args[n];
    return ps2_r32(f->sp + 4u * (u32)(n - 8));
}

static int table_sorted = -1;

static u8 *host_of(u32 guest) {
    if (table_sorted < 0) {
        table_sorted = 1;
        for (unsigned i = 1; i < ps2_func_count; i++)
            if (ps2_func_table[i - 1].addr >= ps2_func_table[i].addr) {
                table_sorted = 0;
                break;
            }
    }
    if (table_sorted) {
        unsigned lo = 0, hi = ps2_func_count;
        while (lo < hi) {
            unsigned mid = lo + (hi - lo) / 2u;
            if (ps2_func_table[mid].addr == guest)
                return (u8 *)(void *)ps2_func_table[mid].fn;
            if (ps2_func_table[mid].addr < guest) lo = mid + 1u;
            else hi = mid;
        }
        return NULL;
    }
    for (unsigned i = 0; i < ps2_func_count; i++)
        if (ps2_func_table[i].addr == guest)
            return (u8 *)(void *)ps2_func_table[i].fn;
    return NULL;
}

static hook_site *site_of(u32 guest) {
    for (unsigned i = 0; i < nsites; i++)
        if (sites[i].guest == guest) return &sites[i];
    return NULL;
}

static const char *who(const char *owner) { return owner ? owner : "?"; }

static int may_patch(const char *what, u32 addr, const char *owner) {
    if (ps2_kernel_on_ee_thread()) return 1;
    ps2_log("hook: %s cannot %s %08X from this thread -- attach from a hook, "
            "a field callback or at load, where the guest is not running "
            "under you", who(owner), what, addr);
    return 0;
}

#if HOOK_SUPPORTED
static u8 *alloc_near(void *anchor, unsigned bytes) {
    SYSTEM_INFO si;
    uintptr_t base, gran;
    GetSystemInfo(&si);
    gran = si.dwAllocationGranularity;
    base = (uintptr_t)anchor & ~(gran - 1u);
    for (uintptr_t d = gran; d < 0x40000000ull; d += gran) {
        void *p;
        p = VirtualAlloc((void *)(base + d), bytes, MEM_COMMIT | MEM_RESERVE,
                         PAGE_EXECUTE_READWRITE);
        if (p) return (u8 *)p;
        if (base > d) {
            p = VirtualAlloc((void *)(base - d), bytes, MEM_COMMIT | MEM_RESERVE,
                             PAGE_EXECUTE_READWRITE);
            if (p) return (u8 *)p;
        }
    }
    return NULL;
}
#endif

int ps2_hook_init(void) {
#if !HOOK_SUPPORTED
    if (!hook_state) {
        hook_state = -1;
        ps2_log("hook: detours are implemented for 64-bit Windows only");
    }
    return -1;
#else
    if (hook_state) return hook_state > 0 ? 0 : -1;
    hook_state = -1;
    if (!ps2_func_count) {
        ps2_log("hook: there are no recompiled functions to hook");
        return -1;
    }
    sites = (hook_site *)calloc(HOOK_MAX_SITES, sizeof *sites);
    stub_pool = alloc_near((void *)ps2_func_table[0].fn, STUB_POOL_BYTES);
    if (!sites || !stub_pool) {
        ps2_log("hook: no executable memory within reach of the code; "
                "detours are unavailable");
        return -1;
    }
    hook_state = 1;
    return 0;
#endif
}

#if HOOK_SUPPORTED
static int write_detour(hook_site *s) {
    DWORD old;
    unsigned id = (unsigned)(s - sites);
    u8 *stub = stub_pool + stub_used;
    long long to_thunk, to_stub;

    if (s->patched) return 0;
    for (int i = 0; i < 8; i++) {
        if (s->host[i] == 0x90) continue;
        ps2_log("hook: %08X does not begin with a patch sled -- this exe was "
                "built with PS2_HOOK_ENTRIES=OFF, so hooks are refused",
                s->guest);
        return -1;
    }
    to_thunk = (long long)((u8 *)(void *)ps2_hook_thunk - (stub + 11));
    to_stub = (long long)(stub - (s->host + 5));
    if (to_thunk > 0x7FFFFFFFll || to_thunk < -0x80000000ll
        || to_stub > 0x7FFFFFFFll || to_stub < -0x80000000ll) {
        ps2_log("hook: %08X is out of a 32-bit jump's reach of the stub area",
                s->guest);
        return -1;
    }
    stub[0] = 0x41; stub[1] = 0xBA;
    memcpy(stub + 2, &id, 4);
    stub[6] = 0xE9;
    { int32_t r32 = (int32_t)to_thunk; memcpy(stub + 7, &r32, 4); }
    FlushInstructionCache(GetCurrentProcess(), stub, STUB_BYTES);
    if (!VirtualProtect(s->host, 8, PAGE_EXECUTE_READWRITE, &old)) {
        ps2_log("hook: cannot make %08X writable (%lu)", s->guest,
                (unsigned long)GetLastError());
        return -1;
    }
    s->host[0] = 0xE9;
    { int32_t r32 = (int32_t)to_stub; memcpy(s->host + 1, &r32, 4); }
    VirtualProtect(s->host, 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), s->host, 8);
    stub_used += STUB_BYTES;
    s->stub = stub;
    s->patched = 1;
    return 0;
}
#else
static int write_detour(hook_site *s) { (void)s; return -1; }
#endif

static hook_site *prepare(u32 guest_addr, const char *what, const char *owner) {
    hook_site *s;
    u8 *host;
    if (!may_patch(what, guest_addr, owner)) return NULL;
    if (ps2_hook_init() != 0) return NULL;
    host = host_of(guest_addr);
    if (!host) {
        ps2_log("hook: %08X is not a recompiled function (%s)", guest_addr,
                who(owner));
        return NULL;
    }
    s = site_of(guest_addr);
    if (!s) {
        if (nsites == HOOK_MAX_SITES) {
            ps2_log("hook: %u functions are hooked already, which is all the "
                    "stub area holds; %s cannot hook %08X", HOOK_MAX_SITES,
                    who(owner), guest_addr);
            return NULL;
        }
        s = &sites[nsites];
        memset(s, 0, sizeof *s);
        s->guest = guest_addr;
        s->host = host;
        if (write_detour(s) != 0) return NULL;
        nsites++;
    }
    return s;
}

static int chain_insert(hook_entry *chain, unsigned *n, u32 addr,
                        ps2_hook_fn fn, void *user, int priority,
                        const char *owner, const char *kind) {
    unsigned at;
    if (*n == HOOK_MAX_CHAIN) {
        ps2_log("hook: %08X already has %d %s-hooks on it; %s's is refused",
                addr, HOOK_MAX_CHAIN, kind, who(owner));
        return -1;
    }
    for (at = 0; at < *n; at++)
        if (chain[at].priority < priority) break;
    memmove(&chain[at + 1], &chain[at], (*n - at) * sizeof chain[0]);
    chain[at].fn = fn;
    chain[at].user = user;
    chain[at].priority = priority;
    chain[at].owner = owner;
    chain[at].handle = next_handle++;
    (*n)++;
    {
        const char *nm = ps2_symbol_name(addr);
        ps2_log("hook: %s runs %s %08X%s%s (priority %d)", who(owner), kind,
                addr, nm ? " " : "", nm ? nm : "", priority);
    }
    return chain[at].handle;
}

int ps2_hook_before(u32 guest_addr, ps2_hook_fn fn, void *user,
                    int priority, const char *owner) {
    hook_site *s;
    if (!fn || !(s = prepare(guest_addr, "hook", owner))) return -1;
    return chain_insert(s->before, &s->nbefore, guest_addr, fn, user, priority,
                        owner, "before");
}

int ps2_hook_after(u32 guest_addr, ps2_hook_fn fn, void *user,
                   int priority, const char *owner) {
    hook_site *s;
    if (!fn || !(s = prepare(guest_addr, "hook", owner))) return -1;
    return chain_insert(s->after, &s->nafter, guest_addr, fn, user, priority,
                        owner, "after");
}

int ps2_hook_replace(u32 guest_addr, ps2_hook_fn fn, void *user, int priority,
                     const char *owner) {
    hook_site *s;
    const char *nm = ps2_symbol_name(guest_addr);
    if (!fn || !(s = prepare(guest_addr, "replace", owner))) return -1;
    if (s->replacement) {
        if (s->replacement_priority >= priority) {
            ps2_log("hook: conflict on %08X -- %s (priority %d) already "
                    "replaces it, so %s (priority %d) cannot", guest_addr,
                    who(s->replacement_owner), s->replacement_priority,
                    who(owner), priority);
            return -1;
        }
        ps2_log("hook: conflict on %08X -- %s (priority %d) takes it over "
                "from %s (priority %d)", guest_addr, who(owner), priority,
                who(s->replacement_owner), s->replacement_priority);
    }
    s->replacement_user = user;
    s->replacement_priority = priority;
    s->replacement_owner = owner;
    s->replacement_handle = next_handle++;
    s->replacement = fn;
    ps2_log("hook: %s replaces %08X%s%s (priority %d)", who(owner), guest_addr,
            nm ? " " : "", nm ? nm : "", priority);
    return s->replacement_handle;
}

void ps2_hook_call_original(u32 guest_addr, ps2_ctx *ctx) {
    hook_site *s = site_of(guest_addr);
    u8 *host = s ? s->host : host_of(guest_addr);
    if (!host) {
        ps2_log("hook: call_original on %08X, which is not a recompiled "
                "function", guest_addr);
        return;
    }
    ((ps2_fn)(void *)(s && s->patched ? host + 8 : host))(ctx);
}

int ps2_hook_redirect(u32 from_guest, u32 to_guest, int priority,
                      const char *owner) {
    u8 *target = host_of(to_guest);
    u32 lo, hi;
    redirect *r = NULL;
    ps2_fn original;
    if (!may_patch("redirect", from_guest, owner)) return -1;
    ps2_text_bounds(&lo, &hi);
    if ((from_guest & 3u) || from_guest < lo || from_guest >= hi) {
        ps2_log("hook: %08X is not an instruction address in .text, so %s "
                "cannot redirect it", from_guest, who(owner));
        return -1;
    }
    if (!target) {
        ps2_log("hook: %08X is not a recompiled function, so %s cannot "
                "redirect to it", to_guest, who(owner));
        return -1;
    }
    for (unsigned i = 0; i < nredirects; i++)
        if (redirects[i].from == from_guest) r = &redirects[i];
    if (r) {
        if (r->priority >= priority) {
            ps2_log("hook: conflict on indirect calls to %08X -- %s (priority "
                    "%d) already sends them to %08X, so %s (priority %d) "
                    "cannot", from_guest, who(r->owner), r->priority, r->to,
                    who(owner), priority);
            return -1;
        }
        ps2_log("hook: conflict on indirect calls to %08X -- %s (priority %d) "
                "takes them over from %s (priority %d)", from_guest,
                who(owner), priority, who(r->owner), r->priority);
        original = r->original;
    } else {
        original = ps2_dispatch_lookup(from_guest);
        if (nredirects == credirects) {
            redirect *grown;
            credirects = credirects ? credirects * 2u : 16u;
            grown = (redirect *)realloc(redirects, credirects * sizeof *redirects);
            if (!grown) ps2_fatal("hook: out of memory recording a redirect");
            redirects = grown;
        }
        r = &redirects[nredirects++];
    }
    if (ps2_dispatch_redirect(from_guest, (ps2_fn)(void *)target) != 0) {
        ps2_log("hook: %08X is outside the dispatch table (%s)", from_guest,
                who(owner));
        return -1;
    }
    r->from = from_guest;
    r->to = to_guest;
    r->original = original;
    r->priority = priority;
    r->owner = owner;
    r->handle = next_handle++;
    ps2_log("hook: %s sends indirect calls for %08X to %08X (priority %d)",
            who(owner), from_guest, to_guest, priority);
    return r->handle;
}

static int chain_remove(hook_entry *chain, unsigned *n, int handle, u32 addr,
                        const char *kind) {
    for (unsigned i = 0; i < *n; i++) {
        if (chain[i].handle != handle) continue;
        ps2_log("hook: %s's %s-hook on %08X removed", who(chain[i].owner),
                kind, addr);
        memmove(&chain[i], &chain[i + 1], (*n - i - 1) * sizeof chain[0]);
        (*n)--;
        return 0;
    }
    return -1;
}

int ps2_hook_remove(int handle) {
    if (handle <= 0) return -1;
    if (!ps2_kernel_on_ee_thread()) {
        ps2_log("hook: a hook can only be removed from a thread that holds "
                "the EE");
        return -1;
    }
    for (unsigned i = 0; i < nsites; i++) {
        hook_site *s = &sites[i];
        if (chain_remove(s->before, &s->nbefore, handle, s->guest, "before") == 0
            || chain_remove(s->after, &s->nafter, handle, s->guest, "after") == 0)
            return 0;
        if (s->replacement && s->replacement_handle == handle) {
            ps2_log("hook: %s no longer replaces %08X",
                    who(s->replacement_owner), s->guest);
            s->replacement = NULL;
            s->replacement_user = NULL;
            s->replacement_owner = NULL;
            s->replacement_handle = 0;
            return 0;
        }
    }
    for (unsigned i = 0; i < nredirects; i++) {
        redirect *r = &redirects[i];
        if (r->handle != handle) continue;
        ps2_dispatch_redirect(r->from, r->original);
        ps2_log("hook: %s's redirect of %08X removed", who(r->owner), r->from);
        *r = redirects[--nredirects];
        return 0;
    }
    return -1;
}

static u64 selftest_calls;

static int selftest_hook(ps2_ctx *ctx, void *user) {
    (void)ctx;
    (void)user;
    selftest_calls++;
    return 0;
}

/* PS2_TRACE_TEXCACHE=N: AC4's terrain texture cache (sub_0013B2F8 builds the
   tile uploads): its slot counter and first slots before and after the
   first N calls. */
static u32 tc_obj;
static long tc_left;
static void tc_dump(const char *when, u32 o) {
    u32 cnt = ps2_r32(o + 288u), p292 = ps2_r32(o + 292u), p296 = ps2_r32(o + 296u);
    u32 p300 = ps2_r32(o + 300u), p280 = ps2_r32(o + 280u);
    char b[256];
    int n = 0;
    for (u32 k = 0; k < 8u && p292; k++)
        n += snprintf(b + n, sizeof b - (size_t)n, " %04X/%04X",
                      ps2_r16(p292 + k * 2u), p296 ? ps2_r16(p296 + k * 2u) : 0u);
    b[n] = 0;
    ps2_log("texcache %s obj=%08X cnt=%u +280=%08X +292=%08X +296=%08X +300=%08X |%s",
            when, o, cnt, p280, p292, p296, p300, b);
}
static int tc_before(ps2_ctx *ctx, void *user) {
    (void)user;
    tc_obj = ctx->r[4].uw[0];
    if (tc_left > 0) tc_dump("before", tc_obj);
    return 0;
}
static int tc_after(ps2_ctx *ctx, void *user) {
    (void)ctx; (void)user;
    if (tc_left > 0) {
        u32 o = tc_obj, cnt = ps2_r32(o + 288u), p292 = ps2_r32(o + 292u);
        u32 p296 = ps2_r32(o + 296u), p300 = ps2_r32(o + 300u), p280 = ps2_r32(o + 280u);
        tc_dump("after ", o);
        for (u32 k = 0; k < cnt && k < 128u; k++) {
            u32 e = ps2_r16(p292 + k * 2u), id = ps2_r16(p296 + k * 2u);
            ps2_log("texcache   [%3u] entry=%04X slot=%u id=%u  tab300[id]=%04X tab280[id]=%02X",
                    k, e, e & 1023u, id, id < 1024u ? ps2_r16(p300 + id * 2u) : 0xFFFFu,
                    id < 1024u ? ps2_r8(p280 + id) : 0xFFu);
        }
        tc_left--;
    }
    return 0;
}
void ps2_hook_texcache_attach(long n);
void ps2_hook_texcache_attach(long n) {
    tc_left = n;
    if (ps2_hook_before(0x0013B2F8u, tc_before, NULL, 0, "texcache-trace") > 0
        && ps2_hook_after(0x0013B2F8u, tc_after, NULL, 0, "texcache-trace") > 0)
        ps2_log("hook: texture-cache trace on 0013B2F8 (%ld calls)", n);
}

/* AC4 widescreen.  Every camera goes through sceVu0ViewScreenMatrix
   (00263718: m, scrz, ax, ay, cx, cy, zmin, zmax, nearz, farz); ax scales
   screen X.  With widescreen on, the on-screen cameras get a wider virtual
   screen (below) and ax shrinks by (4/3) / aspect, so the 4:3 frame buffer
   holds a wider view that the presentation stretches back out.  Other
   callers only have ax scaled; the aircraft self-shadow (called from
   001146BC) projects into its own texture and is left alone.  The HUD is
   kept 4:3 in ps2_gs.c.  PS2_TRACE_VSM=1 logs each distinct call;
   PS2_VSM_SKIP=ra,... (hex) leaves more callers alone. */
#include "ps2_settings.h"
#include "ps2_vk.h"
static u32 vsm_skip[8] = { 0x001146C4u };
static unsigned vsm_nskip = 1;
static int vsm_trace;
static struct { u32 orig, scaled; } vsm_wide[16];
static unsigned vsm_nwide;
static int vsm_before(ps2_ctx *ctx, void *user) {
    u32 ra = ctx->r[31].uw[0];
    unsigned k;
    float aspect, scale;
    (void)user;
    if (vsm_trace) {
        static u32 seen[64];
        static unsigned nseen;
        u32 key = ra ^ ctx->f[13].u ^ (ctx->f[12].u << 1) ^ (u32)ps2_cfg.widescreen;
        for (k = 0; k < nseen && seen[k] != key; k++) {}
        if (k == nseen && nseen < 64u && (ra == 0x00102AC8u || ra == 0x00142208u)) {
            u32 c = ctx->r[4].uw[0] - 96u;
            ps2_fpr f[8];
            for (unsigned i = 0; i < 4; i++) f[i].u = ps2_r32(c + 352u + i * 4u);
            f[4].u = ps2_r32(c + 384u); f[5].u = ps2_r32(c + 388u);
            f[6].u = ps2_r32(c + 400u); f[7].u = ps2_r32(c + 404u);
            ps2_log("vsm cam %08X: 352=%g 356=%g 360=%g 364=%g 384=%g 388=%g vp=%d,%d %dx%d "
                    "400=%g 404=%g 376=%g 380=%g flags=%08X", c, f[0].f, f[1].f, f[2].f, f[3].f,
                    f[4].f, f[5].f, (s16)ps2_r16(c + 392u), (s16)ps2_r16(c + 394u),
                    (s16)ps2_r16(c + 396u), (s16)ps2_r16(c + 398u), f[6].f, f[7].f,
                    ctx->f[15].f, ctx->f[16].f, ps2_r32(c + 408u));
        }
        if (k == nseen && nseen < 64u) {
            ps2_fpr farz;
            farz.u = ps2_r32(ctx->r[29].uw[0]);
            seen[nseen++] = key;
            ps2_log("vsm ra=%08X m=%08X scrz=%g ax=%g ay=%g cx=%g cy=%g zmin=%g zmax=%g "
                    "near=%g far=%g ws=%d", ra, ctx->r[4].uw[0], ctx->f[12].f, ctx->f[13].f,
                    ctx->f[14].f, ctx->f[15].f, ctx->f[16].f, ctx->f[17].f, ctx->f[18].f,
                    ctx->f[19].f, farz.f, ps2_cfg.widescreen);
        }
    }
    for (k = 0; k < vsm_nskip; k++) if (vsm_skip[k] == ra) return 0;
    aspect = ps2_vk_game_aspect();
    scale = aspect > 1.34f ? (4.0f / 3.0f) / aspect : 1.0f;
    if (ra == 0x00102AC8u || ra == 0x00142208u || ra == 0x00246CF0u) {
        /* m is the camera's own matrix (camera + 96).  The camera keeps the
           width of its virtual screen at +352 (640, against 480 high at
           +356); ax is the viewport width over it, and the view cone that
           culls the world and clips the sea haze is worked out from it too.
           Widen it there, so all of them agree: 640 becomes 853.33 at 16:9.
           Cameras copy these fields between each other, so a value this hook
           wrote is recognised wherever it turns up and never widened twice. */
        u32 cam = ctx->r[4].uw[0] - 96u;
        ps2_fpr cur, orig, want;
        cur.u = ps2_r32(cam + 352u);
        orig.u = cur.u;
        for (k = 0; k < vsm_nwide; k++)
            if (vsm_wide[k].scaled == cur.u) { orig.u = vsm_wide[k].orig; break; }
        want.f = orig.f / scale;
        if (want.u != cur.u && want.f > 0.0f && cur.f > 0.0f) {
            ps2_w32(cam + 352u, want.u);
            ctx->f[13].f *= cur.f / want.f;
            if (want.u != orig.u) {
                for (k = 0; k < vsm_nwide && vsm_wide[k].scaled != want.u; k++) {}
                if (k == vsm_nwide && vsm_nwide < 16u) {
                    vsm_wide[vsm_nwide].orig = orig.u;
                    vsm_wide[vsm_nwide].scaled = want.u;
                    vsm_nwide++;
                }
            }
        }
        return 0;
    }
    ctx->f[13].f *= scale;
    return 0;
}
/* PS2_GAME_TIMINGS=<csv>: one row per game frame, taken at the game's own
   vsync wait (sceGsSyncV).  `work_ms` is the time from one wait's return to the
   next one's entry, `fields` how many vertical blanks the frame took.  A frame
   over one field makes the game skip a blank and run in slow motion while the
   field clock and the presented FPS stay at 60, which no other log shows. */
void ps2_vu1_speed_counters(u64 *, u64 *, u64 *);
u64 ps2_kernel_vblank_count(void);
static FILE *gt_file;
static struct { double out, in; u64 field, runs, insns; } gt;
static int gt_before(ps2_ctx *ctx, void *user) {
    (void)ctx; (void)user;
    gt.in = ps2_wall_seconds();
    return 0;
}
static int gt_after(ps2_ctx *ctx, void *user) {
    double now = ps2_wall_seconds();
    u64 field = ps2_kernel_vblank_count(), runs, insns, guards;
    (void)ctx; (void)user;
    ps2_vu1_speed_counters(&runs, &insns, &guards);
    if (gt_file && gt.out > 0.0)
        fprintf(gt_file, "%llu,%llu,%.3f,%.3f,%llu,%llu\n",
                (unsigned long long)field, (unsigned long long)(field - gt.field),
                (gt.in - gt.out) * 1000.0, (now - gt.out) * 1000.0,
                (unsigned long long)(runs - gt.runs),
                (unsigned long long)(insns - gt.insns));
    gt.out = now; gt.field = field; gt.runs = runs; gt.insns = insns;
    return 0;
}
static void gt_attach(void) {
    const char *path = getenv("PS2_GAME_TIMINGS");
    if (!path || !*path) return;
    gt_file = fopen(path, "w");
    if (!gt_file) { ps2_log("game timings: cannot write %s", path); return; }
    fprintf(gt_file, "field,fields,work_ms,frame_ms,vu1_runs,vu1_insns\n");
    if (ps2_hook_before(0x00261C20u, gt_before, NULL, 0, "game-timings") <= 0
        || ps2_hook_after(0x00261C20u, gt_after, NULL, 0, "game-timings") <= 0)
        ps2_log("game timings: cannot attach to sceGsSyncV");
}

void ps2_hook_ac4_widescreen_attach(void);
void ps2_hook_ac4_widescreen_attach(void) {
    const char *e = getenv("PS2_VSM_SKIP");
    gt_attach();
    vsm_trace = getenv("PS2_TRACE_VSM") != NULL;
    while (e && *e && vsm_nskip < 8u) {
        char *end;
        vsm_skip[vsm_nskip++] = (u32)strtoul(e, &end, 16);
        e = *end ? end + 1 : end;
    }
    if (ps2_hook_before(0x00263718u, vsm_before, NULL, 0, "ac4-widescreen") <= 0)
        ps2_log("hook: cannot attach the widescreen camera to 00263718");
}

void ps2_hook_selftest_attach(void);
void ps2_hook_selftest_attach(void) {
    if (ps2_hook_before(0x0011DB30u, selftest_hook, NULL, 0,
                        "hook-selftest") > 0)
        ps2_log("hook: self-test attached to 0011DB30");
}

static void report_chain(const hook_entry *chain, unsigned n, const char *kind) {
    for (unsigned k = 0; k < n; k++)
        ps2_log("      %-7s %s (priority %d)", kind, who(chain[k].owner),
                chain[k].priority);
}

void ps2_hook_report(void) {
    if (selftest_calls)
        ps2_log("hook: self-test saw %llu call(s) of 0011DB30",
                (unsigned long long)selftest_calls);
    if (!nsites && !nredirects) return;
    ps2_log("---- hooks ----");
    for (unsigned i = 0; i < nsites; i++) {
        const hook_site *s = &sites[i];
        const char *nm = ps2_symbol_name(s->guest);
        ps2_log("   %08X %-24s %llu call(s)%s", s->guest, nm ? nm : "",
                (unsigned long long)s->calls,
                s->replacement ? "  [body replaced]" : "");
        report_chain(s->before, s->nbefore, "before:");
        if (s->replacement)
            ps2_log("      body:   %s (priority %d), declined %llu time(s)",
                    who(s->replacement_owner), s->replacement_priority,
                    (unsigned long long)s->declined);
        report_chain(s->after, s->nafter, "after:");
        if (s->after_skipped)
            ps2_log("      after-hooks skipped on %llu call(s) nested more "
                    "than %d deep (a guest loop running through this "
                    "function by tail jumps)",
                    (unsigned long long)s->after_skipped, HOOK_MAX_CALL_DEPTH);
    }
    for (unsigned i = 0; i < nredirects; i++)
        ps2_log("   indirect %08X -> %08X  %s (priority %d)", redirects[i].from,
                redirects[i].to, who(redirects[i].owner), redirects[i].priority);
}
