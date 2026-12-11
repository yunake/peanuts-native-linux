#!/usr/bin/env python3
"""Applies Peanuts Native for Linux's few edits to a Peanuts Native source tree (igawa6/peanuts-native), in place.

Every edit is marked PNL and guarded by PEANUTS_LINUX, so the Android build of the same tree is unchanged. Each one must match exactly once:
a changed upstream file stops the build here with the file and the text that moved, instead of building something half-patched.
  usage: patch_upstream.py <peanuts-native tree>
"""
import sys
from pathlib import Path

EDITS = [
    # Direct updates only extract updates/<version>/exefs. Recognize them as dumps in
    # the PC wrapper too, so it still sets up the game's native decoders.
    ("peanuts/scripts/peanuts_build.py",
     "    return (d / 'base' / 'exefs').is_dir() or (d / 'exefs').is_dir()",
     "    return (d / 'nsp-direct.tsv').is_file() or (d / 'base' / 'exefs').is_dir() or (d / 'exefs').is_dir()  # PNL"),

    # Vulkan: the window system's instance extensions (SDL's) instead of VK_KHR_android_surface; the loader under its runtime name
    ("dm/gfx/vk_android/vka_dev.c",
     '    if (!lib) lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);\n',
     '#ifdef PEANUTS_LINUX   // PNL: the runtime loader is libvulkan.so.1 (libvulkan.so is only in the -devel package)\n'
     '    if (!lib) lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);\n'
     '#endif\n'
     '    if (!lib) lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);\n'),
    ("dm/gfx/vk_android/vka_dev.c",
     '    const char *iext[4]; uint32_t niext = 0;\n'
     '    if (has_ext(ie, ne, VK_KHR_SURFACE_EXTENSION_NAME) && has_ext(ie, ne, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)) { iext[niext++] = VK_KHR_SURFACE_EXTENSION_NAME; iext[niext++] = VK_KHR_ANDROID_SURFACE_EXTENSION_NAME; V.has_android_surface = 1; }\n',
     '    const char *iext[16]; uint32_t niext = 0;   // PNL: room for the window system\'s extensions\n'
     '#ifdef PEANUTS_LINUX   // PNL: the extensions SDL needs for the game window (VK_KHR_surface + Wayland or X11), all present or none\n'
     '    { uint32_t nw = 0; const char *const *we = pnl_window_instance_extensions(&nw); int all = nw > 0 && nw <= 12;\n'
     '      for (uint32_t i = 0; all && i < nw; i++) if (!has_ext(ie, ne, we[i])) { VRED("the window system needs instance extension %s, which this driver lacks", we[i]); all = 0; }\n'
     '      if (all) { for (uint32_t i = 0; i < nw; i++) iext[niext++] = we[i]; V.has_android_surface = 1; VLOG("window system: %u instance extensions (%s%s)", nw, we[0], nw > 1 ? ", ..." : ""); } }\n'
     '#else\n'
     '    if (has_ext(ie, ne, VK_KHR_SURFACE_EXTENSION_NAME) && has_ext(ie, ne, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)) { iext[niext++] = VK_KHR_SURFACE_EXTENSION_NAME; iext[niext++] = VK_KHR_ANDROID_SURFACE_EXTENSION_NAME; V.has_android_surface = 1; }\n'
     '#endif\n'),
    ("dm/gfx/vk_android/vka_dev.c",
     '#include <dlfcn.h>\n',
     '#include <dlfcn.h>\n'
     '#ifdef PEANUTS_LINUX\n#include <android/native_window.h>   // PNL: pnl_window_instance_extensions\n#endif\n'),
    # The present: the surface made by SDL for the game window
    ("dm/gfx/vk_android/vka_present.c",
     '        VkAndroidSurfaceCreateInfoKHR si = {VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, .window = w};\n'
     '        VkResult r = vk.vkCreateAndroidSurfaceKHR(V.inst, &si, NULL, &g_surf); VkBool32 ok = VK_FALSE;\n',
     '#ifdef PEANUTS_LINUX   // PNL: the game window\'s surface, made by SDL (Wayland or X11)\n'
     '        uint64_t sh = 0; VkResult r = pnl_window_create_surface(w, (void *)V.inst, &sh) ? VK_ERROR_INITIALIZATION_FAILED : VK_SUCCESS; g_surf = (VkSurfaceKHR)sh; VkBool32 ok = VK_FALSE;\n'
     '#else\n'
     '        VkAndroidSurfaceCreateInfoKHR si = {VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, .window = w};\n'
     '        VkResult r = vk.vkCreateAndroidSurfaceKHR(V.inst, &si, NULL, &g_surf); VkBool32 ok = VK_FALSE;\n'
     '#endif\n'),
    # A command record the replay cannot read (a list's jump or handle into memory that is gone: Mystery Dungeon DX read 0x4160xxxxxx, outside the guest address space,
    # about 77 s in, twice, with the replay worker on and off): the rest of that list is dropped (one frame's draws) instead of the process ending. Only an address with
    # nothing mapped (mincore: ENOMEM) is taken; a mapped page another hook guards (pool swaps, dirty tracking) goes on to that hook
    ("dm/gfx/vk_android/vka_exec.c",
     'static int exec(const uint8_t *p, int depth) {   // 1: parked at a wait (g_pk holds where it goes on)\n'
     '    for (;;) {\n'
     '        op_hdr h; memcpy(&h, p, sizeof h);\n',
     '#ifdef PEANUTS_LINUX   // PNL: guarded record reads (scripts/patch_upstream.py)\n'
     '#include <setjmp.h>\n#include <signal.h>\n#include <errno.h>\n#include <sys/mman.h>\n#include <unistd.h>\n'
     'void dm_fault_hook_register(int (*fn)(void *addr, int is_write, void *uc));\n'
     'static __thread jmp_buf *g_hdr_guard;\n'
     'static _Atomic uint64_t g_hdr_faults;\n'
     'static int hdr_fault(void *addr, int is_write, void *uc) {\n'
     '    (void)uc; jmp_buf *j = g_hdr_guard; if (!j || is_write) return 0;\n'
     '    unsigned char v; long pg = sysconf(_SC_PAGESIZE); int e = errno;\n'
     '    int gone = mincore((void *)((uintptr_t)addr & ~(uintptr_t)(pg - 1)), (size_t)pg, &v) != 0 && errno == ENOMEM; errno = e;\n'
     '    if (!gone) return 0;\n'
     '    g_hdr_guard = NULL; _longjmp(*j, 1);\n'
     '}\n'
     'static int hdr_read(op_hdr *h, const uint8_t *p) {\n'
     '    static _Atomic int hooked; if (!atomic_load(&hooked)) { int z = 0; if (atomic_compare_exchange_strong(&hooked, &z, 1)) dm_fault_hook_register(hdr_fault); }\n'
     '    jmp_buf j;\n'
     '    if (_setjmp(j)) {\n'
     '        sigset_t m; sigemptyset(&m); sigaddset(&m, SIGSEGV); sigaddset(&m, SIGBUS); pthread_sigmask(SIG_UNBLOCK, &m, NULL);\n'
     '        uint64_t n = atomic_fetch_add(&g_hdr_faults, 1);\n'
     '        if (n < 8 || n % 100 == 0) VRED("command record at %p not readable (nothing mapped there): the rest of its list dropped (%llu so far)", (const void *)p, (unsigned long long)n + 1);\n'
     '        return 0;\n'
     '    }\n'
     '    g_hdr_guard = &j; atomic_signal_fence(memory_order_seq_cst);   // (the fences keep the compiler from dropping the guard store around the load)\n'
     '    memcpy(h, p, sizeof *h); atomic_signal_fence(memory_order_seq_cst); g_hdr_guard = NULL;\n'
     '    return 1;\n'
     '}\n'
     '#endif\n'
     'static int exec(const uint8_t *p, int depth) {   // 1: parked at a wait (g_pk holds where it goes on)\n'
     '    for (;;) {\n'
     '#ifdef PEANUTS_LINUX\n'
     '        op_hdr h; if (!hdr_read(&h, p)) return 0;   // PNL\n'
     '#else\n'
     '        op_hdr h; memcpy(&h, p, sizeof h);\n'
     '#endif\n'),
    # Guest memory without the CPU cache (DM_VK_GUEST_UNCACHED=1): the memory type the GPU reads the game's pools from, chosen without HOST_CACHED. A test for
    # Mystery Dungeon DX on the Thor (mainline msm + Turnip): CPU-written vertex data (posed models, text) torn on screen, worse the more pools are placed
    ("dm/gfx/vk_android/vka_dev.c",
     '    if (V.guest_type == UINT32_MAX) V.guest_type = vka_mem_type(~0u, HV, 0);\n',
     '    if (V.guest_type == UINT32_MAX) V.guest_type = vka_mem_type(~0u, HV, 0);\n'
     '#ifdef PEANUTS_LINUX   // PNL: DM_VK_GUEST_UNCACHED=1 (scripts/patch_upstream.py)\n'
     '    { char tl[256] = ""; int k = 0; for (uint32_t i = 0; i < V.memp.memoryTypeCount && k < 200; i++) k += snprintf(tl + k, sizeof tl - k, " %u:%#x", i, V.memp.memoryTypes[i].propertyFlags);\n'
     '      VLOG("memory types:%s", tl); }\n'
     '    { const char *e = getenv("DM_VK_GUEST_UNCACHED"); if (e && atoi(e)) {\n'
     '        uint32_t t = vka_mem_type(~0u, HV | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);\n'
     '        if (t == UINT32_MAX) t = vka_mem_type(~0u, HV, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);\n'
     '        if (t != UINT32_MAX) { V.guest_type = t; VLOG("DM_VK_GUEST_UNCACHED=1: guest memory type %u (%#x), not cached by the CPU", t, V.memp.memoryTypes[t].propertyFlags); }\n'
     '        else VRED("DM_VK_GUEST_UNCACHED=1: no host-visible coherent type without HOST_CACHED: guest memory type kept"); } }\n'
     '#endif\n'),
    # (pnl_mapped: an address with a mapping under it; host memory counts: some control sections are the host's own copies)
    ("dm/gfx/nvn/hle_nvn.c",
     'static int keys_hash(const NVNshaderData *sd, int mapped, uint8_t out[8]) {\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '#include <sys/mman.h>\n'
     'static int pnl_mapped(uintptr_t a) { if (a < 0x10000 || a >= (1ull << 48)) return 0; unsigned char v; return mincore((void *)(a & ~(uintptr_t)4095), 4096, &v) == 0; }\n'
     '#endif\n'
     'static int keys_hash(const NVNshaderData *sd, int mapped, uint8_t out[8]) {\n'),
    # A program's shader key is made at its first draw, on the replay thread, from the guest program object's control and code pointers. Mystery Dungeon DX
    # freed and reused a program object before that draw was replayed (4.5 minutes in, its control pointer read as 0x54fc934961660000): a pointer outside the
    # guest address space now gives no key (the draw is skipped) instead of a crash
    ("dm/gfx/nvn/hle_nvn.c",
     '    if (!sd->control) return 0;\n'
     '    nvn_ctl_lens(sd->control, &nctl, &ncode);\n'
     '    int code = sd->data && ncode && ncode < (1u << 24);\n',
     '    if (!sd->control) return 0;\n'
     '#ifdef PEANUTS_LINUX   // PNL: pointers of a program object the game reused (scripts/patch_upstream.py)\n'
     '    { uintptr_t ca = (uintptr_t)sd->control;\n'
     '      if (!pnl_mapped(ca) || !pnl_mapped(ca + 0x880 - 1)) { static _Atomic int nr; if (atomic_fetch_add(&nr, 1) < 8) LOG("[RED] nvn: a program\'s control section at %#lx is not mapped (a program object reused before its draw was replayed?): no key, the draw is skipped", (unsigned long)ca); return 0; } }\n'
     '#endif\n'
     '    nvn_ctl_lens(sd->control, &nctl, &ncode);\n'
     '    int code = sd->data && ncode && ncode < (1u << 24);\n'
     '#ifdef PEANUTS_LINUX\n'
     '    { uintptr_t da = (uintptr_t)sd->data; if (code && !(pnl_mapped(da) && pnl_mapped(da + ncode - 1))) code = 0; }\n'
     '#endif\n'),
    # A module that compares the whole 20-byte build ID (Kirby's) rejects the host's 8-byte one: asked again with each full ID the manifest lists for this build
    ("dm/peanuts/rt/mods/mod_module.cpp",
     '        if (!api->supports_build(build.c_str())) {\n',
     '        bool pnl_build_ok = api->supports_build(build.c_str());   // PNL (scripts/patch_upstream.py)\n'
     '        for (const auto& b : builds) {\n'
     '            if (pnl_build_ok) break;\n'
     '            std::string full = Upper(b); while (full.size() < 64) full.push_back(\'0\');\n'
     '            std::string host = build; while (host.size() > 16 && host.back() == \'0\') host.pop_back();\n'
     '            if (full != build && (full.starts_with(host) || build.starts_with(Upper(b)))) pnl_build_ok = api->supports_build(full.c_str());\n'
     '        }\n'
     '        if (!pnl_build_ok) {\n'),
    # 0.1.10's GL interop (vka_gl.c) opens the system's EGL and GLES: on Linux their names carry the major version
    ("dm/gfx/vk_android/vka_gl.c",
     '    g_gles_lib = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);   // (libGLESv3.so is the same library)\n',
     '    g_gles_lib = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);   // (libGLESv3.so is the same library)\n'
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '    if (!g_egl_lib) g_egl_lib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);\n'
     '    if (!g_gles_lib) g_gles_lib = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);\n'
     '#endif\n'),
    # The companion's read cache takes the guest block's lines by their name ([anon:nxnative guest], prctl PR_SET_VMA_ANON_NAME). A kernel without anonymous VMA
    # names (ArmadaOS's) names none, so every read of the game's heap was a system call: Kirby's companion 2,800 a tick and 2,400 refused (the GPU's placed
    # pools, which process_vm_readv cannot read), the bottom screen far behind. On Linux any readable line inside the guest address space is the block's
    ("dm/peanuts/peanuts.c",
     '        if (!strstr(line, "[anon:nxnative guest]")) continue;   // the name first: most lines are not the guest\'s, and need no parsing\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '        if (!strstr(line, "[anon:nxnative guest]")) {\n'
     '            extern int dm_guest_as_contains(uintptr_t a);\n'
     '            uint64_t ga, gb; char gp[8];\n'
     '            // only the block\'s own anonymous memory, as the name marks it on Android: not the GPU\'s placed segments (a file of /dev/dri) or any other file\n'
     '            if (strchr(line, \'/\') || strchr(line, \'[\') || (getenv("PNL_COMPANION_FAST_READS") && getenv("PNL_COMPANION_FAST_READS")[0] == \'0\')) continue;   // on unless =0: the Kirby crash came back without it too (1.3.39, the same pc as 1.3.35), so it was not the cause\n'
     '            if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %7s", &ga, &gb, gp) != 3 || gp[0] != \'r\' || gb <= ga || !dm_guest_as_contains((uintptr_t)ga) || !dm_guest_as_contains((uintptr_t)(gb - 1))) continue;\n'
     '        }\n'
     '#else\n'
     '        if (!strstr(line, "[anon:nxnative guest]")) continue;   // the name first: most lines are not the guest\'s, and need no parsing\n'
     '#endif\n'),
    # The companion's reads the kernel answers, a page at a time (PNL). Kirby's companion made 80,000 reads a tick of a byte or so each (pointer walks), every one a
    # process_vm_readv: 170 ms a tick, a whole core, the bottom screen at ~6 Hz. Plain loads of the game's memory (the read cache above) crashed Kirby, so the kernel
    # still does every read, but by whole 4 KiB pages kept for the rest of the tick: one system call where there were hundreds. A page the kernel refuses is
    # remembered as refused for the tick too. The companion's own writes drop the pages they touch. PNL_COMPANION_PAGE_CACHE=0 turns it off
    ("dm/peanuts/peanuts.c",
     'static int rt_mem_read(void *u, uint64_t addr, void *buf, size_t len) {\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '#define PNL_PC_BITS 11\n'
     'typedef struct { uint64_t pg; uint32_t epoch; int32_t ok; uint8_t d[4096]; } pnl_pc_ent;\n'
     'static pnl_pc_ent *g_pnl_pc; static pthread_mutex_t g_pnl_pc_mu = PTHREAD_MUTEX_INITIALIZER;\n'
     'static _Atomic uint32_t g_pnl_pc_epoch = 1; static _Atomic uint64_t g_pnl_pc_fills, g_pnl_pc_reads;\n'
     'static int pnl_pc_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("PNL_COMPANION_PAGE_CACHE"); on = !(e && e[0] == \'0\'); } return on; }\n'
     'static inline pnl_pc_ent *pnl_pc_slot(uint64_t pg) { return &g_pnl_pc[(uint32_t)((pg >> 12) * 2654435761u) >> (32 - PNL_PC_BITS)]; }\n'
     '// What is mapped, from /proc/self/maps (read again at most every 100 ms on a miss, and once a second): a page in no readable mapping is refused without a\n'
     '// system call. Kirby\'s companion sweeps the heap\'s whole 4 GiB region a page at a time; 577,000 of its million reads a tick were of unmapped pages\n'
     'typedef struct { uint64_t a, b; int r; } pnl_map;\n'
     'static pnl_map *g_pm; static int g_npm, g_pm_cap; static int64_t g_pm_ms;\n'
     'static void pnl_maps_load(void) {\n'
     '    FILE *f = fopen("/proc/self/maps", "r"); if (!f) return;\n'
     '    char line[600]; int n = 0;\n'
     '    while (fgets(line, sizeof line, f)) {\n'
     '        uint64_t a, b; char pm[8];\n'
     '        if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %7s", &a, &b, pm) != 3) continue;\n'
     '        if (n == g_pm_cap) { int c = g_pm_cap ? g_pm_cap * 2 : 1024; pnl_map *x = realloc(g_pm, (size_t)c * sizeof *x); if (!x) break; g_pm = x; g_pm_cap = c; }\n'
     '        g_pm[n].a = a; g_pm[n].b = b; g_pm[n].r = pm[0] == \'r\'; n++;\n'
     '    }\n'
     '    fclose(f); g_npm = n; g_pm_ms = mono_ns() / 1000000;\n'
     '}\n'
     'static int pnl_maps_readable(uint64_t pg) {\n'
     '    int lo = 0, hi = g_npm - 1;\n'
     '    while (lo <= hi) { int m = (lo + hi) / 2; if (g_pm[m].a > pg) hi = m - 1; else if (g_pm[m].b <= pg) lo = m + 1; else return g_pm[m].r; }\n'
     '    return 0;\n'
     '}\n'
     'static int pnl_pc_read(uint64_t addr, void *buf, size_t len) {   // 0 read, nonzero refused (as plat_mem_read)\n'
     '    if (!pnl_pc_on() || !len || addr + len < addr) return plat_mem_read(addr, buf, len);\n'
     '    pthread_mutex_lock(&g_pnl_pc_mu);\n'
     '    if (!g_pnl_pc) g_pnl_pc = calloc((size_t)1 << PNL_PC_BITS, sizeof *g_pnl_pc);\n'
     '    if (!g_pnl_pc) { pthread_mutex_unlock(&g_pnl_pc_mu); return plat_mem_read(addr, buf, len); }\n'
     '    uint32_t ep = atomic_load(&g_pnl_pc_epoch); int r = 0; uint8_t *out = buf;\n'
     '    while (len) {\n'
     '        uint64_t pg = addr & ~0xfffull; size_t off = (size_t)(addr - pg), k = 4096 - off; if (k > len) k = len;\n'
     '        pnl_pc_ent *e = pnl_pc_slot(pg);\n'
     '        if (e->pg != pg || e->epoch != ep) {\n'
     '            int64_t nowm = mono_ns() / 1000000;\n'
     '            if (!g_npm || nowm - g_pm_ms > 1000) pnl_maps_load();\n'
     '            int rd = pnl_maps_readable(pg);\n'
     '            if (!rd && nowm - g_pm_ms > 100) { pnl_maps_load(); rd = pnl_maps_readable(pg); }\n'
     '            e->pg = pg; e->epoch = ep; e->ok = 0;\n'
     '            if (rd) { e->ok = !plat_mem_read(pg, e->d, 4096); atomic_fetch_add_explicit(&g_pnl_pc_fills, 1, memory_order_relaxed); }\n'
     '        }\n'
     '        if (!e->ok) { r = -1; break; }\n'
     '        memcpy(out, e->d + off, k); out += k; addr += k; len -= k;\n'
     '    }\n'
     '    pthread_mutex_unlock(&g_pnl_pc_mu);\n'
     '    atomic_fetch_add_explicit(&g_pnl_pc_reads, 1, memory_order_relaxed);\n'
     '    static _Atomic int64_t said; int64_t now = mono_ns() / 1000000;\n'
     '    if (now - atomic_load(&said) >= 30000) { atomic_store(&said, now); uint64_t f = atomic_exchange(&g_pnl_pc_fills, 0), n = atomic_exchange(&g_pnl_pc_reads, 0);\n'
     '        __android_log_print(ANDROID_LOG_INFO, "peanuts", "companion page cache (Linux): %llu reads answered with %llu page reads of the kernel in the last 30 s", (unsigned long long)n, (unsigned long long)f); }\n'
     '    return r;\n'
     '}\n'
     'static void pnl_pc_drop(uint64_t addr, size_t len) {   // the companion wrote here: its pages are read again\n'
     '    if (!len) return;\n'
     '    pthread_mutex_lock(&g_pnl_pc_mu);\n'
     '    if (g_pnl_pc) for (uint64_t pg = addr & ~0xfffull; pg < addr + len && pg >= (addr & ~0xfffull); pg += 4096) { pnl_pc_ent *e = pnl_pc_slot(pg); if (e->pg == pg) e->epoch = 0; }\n'
     '    pthread_mutex_unlock(&g_pnl_pc_mu);\n'
     '}\n'
     '#define PNL_KREAD(a, b, n) pnl_pc_read(a, b, n)\n'
     '#else\n'
     '#define PNL_KREAD(a, b, n) plat_mem_read(a, b, n)\n'
     '#endif\n'
     'static int rt_mem_read(void *u, uint64_t addr, void *buf, size_t len) {\n'),
    ("dm/peanuts/peanuts.c",
     '    if (plat_mem_read(addr, buf, len)) { atomic_fetch_add_explicit(&g_rdn_refused, 1,',
     '    if (PNL_KREAD(addr, buf, len)) { atomic_fetch_add_explicit(&g_rdn_refused, 1,'),
    ("dm/peanuts/peanuts.c",
     '    dm_guest_write_prepare((void *)(uintptr_t)addr, len);\n    if (!plat_mem_write(addr, buf, len)) return 1;\n',
     '    dm_guest_write_prepare((void *)(uintptr_t)addr, len);\n'
     '#ifdef PEANUTS_LINUX\n'
     '    { // PNL: the companion\'s writes are logged (the first 40 and a count), and PNL_COMPANION_WRITES=0 keeps them out of the game (Kirby crashed whenever its companion ran fast)\n'
     '      static int off = -1; if (off < 0) { const char *e = getenv("PNL_COMPANION_WRITES"); off = e && e[0] == \'0\'; }\n'
     '      static _Atomic uint64_t nw; uint64_t k = atomic_fetch_add(&nw, 1);\n'
     '      if (k < 40 || !(k & (k - 1))) { char what[96] = ""; for (int i = 0; i < g_nmod; i++) if (addr >= (uint64_t)(uintptr_t)g_mod[i].base && addr < (uint64_t)(uintptr_t)g_mod[i].base + g_mod[i].size) { snprintf(what, sizeof what, " (%s+0x%" PRIx64 ")", g_mod[i].name, addr - (uint64_t)(uintptr_t)g_mod[i].base); break; }\n'
     '        uint64_t v = 0; memcpy(&v, buf, len < 8 ? len : 8);\n'
     '        __android_log_print(ANDROID_LOG_INFO, "peanuts", "companion write #%llu: %zu bytes at 0x%" PRIx64 "%s, first bytes 0x%" PRIx64 "%s", (unsigned long long)k + 1, len, addr, what, v, off ? " (not written: PNL_COMPANION_WRITES=0)" : ""); }\n'
     '      if (off) return 1; }\n'
     '    pnl_pc_drop(addr, len);\n#endif\n'
     '    if (!plat_mem_write(addr, buf, len)) return 1;\n'),
    ("dm/peanuts/peanuts.c",
     '        pn_rt_tick(g_rt);   // the frames come through the sink above\n',
     '#ifdef PEANUTS_LINUX\n'
     '        { uint32_t ne = atomic_fetch_add(&g_pnl_pc_epoch, 1) + 1; if (!ne) atomic_store(&g_pnl_pc_epoch, 1); }   // a new tick: every page is read again\n'
     '#endif\n'
     '        pn_rt_tick(g_rt);   // the frames come through the sink above\n'),
    # The companion's thread (and the runtime's workers it starts, which inherit both) runs below the game: nice 10, on the slowest cores (the Thor's A510s). Kirby crashed
    # whenever its companion's sweeps held three cores at 100 % beside the game. PNL_COMPANION_NICE / PNL_COMPANION_ANYCORE=1 change it
    ("dm/peanuts/peanuts.c",
     '    pthread_setname_np(pthread_self(), "peanuts-tick");\n',
     '    pthread_setname_np(pthread_self(), "peanuts-tick");\n'
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '    { extern int setpriority(int, unsigned, int);\n'
     '      const char *nv = getenv("PNL_COMPANION_NICE"); int nic = nv ? atoi(nv) : 10;\n'
     '      setpriority(0 /* PRIO_PROCESS */, (unsigned)gettid(), nic);\n'
     '      if (!getenv("PNL_COMPANION_ANYCORE")) {\n'
     '          long ncpu = sysconf(_SC_NPROCESSORS_CONF); long mx[64]; long lo = 0; int have = 0;\n'
     '          for (int i = 0; i < ncpu && i < 64; i++) { char pth[96]; snprintf(pth, sizeof pth, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i); FILE *f = fopen(pth, "r"); mx[i] = 0; if (f) { if (fscanf(f, "%ld", &mx[i]) != 1) mx[i] = 0; fclose(f); } if (mx[i] && (!lo || mx[i] < lo)) lo = mx[i]; }\n'
     '          cpu_set_t cs; CPU_ZERO(&cs);\n'
     '          for (int i = 0; i < ncpu && i < 64; i++) if (lo && mx[i] == lo) { CPU_SET(i, &cs); have++; }\n'
     '          if (have && have < ncpu) sched_setaffinity(0, sizeof cs, &cs);\n'
     '          __android_log_print(ANDROID_LOG_INFO, "peanuts", "companion thread: nice %d, on %d of %ld cores (the slowest, %ld kHz)", nic, have && have < ncpu ? have : (int)ncpu, ncpu, lo);\n'
     '      } }\n'
     '#endif\n'),
    # Read-only texel buffers over GPU stores not yet done (storage buffers, not only storage texel buffers): in place, not the CPU's stale copy
    ("dm/gfx/vk_android/vka_draw.c",
     '    if (gw) tbuf_gw_note(sh, r, addr, bytes, path, (uint32_t)(o % al), al);\n',
     '    if (gw) tbuf_gw_note(sh, r, addr, bytes, path, (uint32_t)(o % al), al);\n#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): a read-only texel buffer the GPU wrote in work that is not done by any other means than a storage texel buffer\n    // (storage buffer stores: vka_tex_gw_read answers 0) was copied from the CPU\'s bytes all the same, which are older than those stores. FINAL FANTASY RESONANCE\'s\n    // particles on the Thor: exploding effects, a crash of its render thread after each battle, GPU hangs. Read in place (or for a dispatch, copied on the GPU) instead.\n    // PNL_TBUF_OPAQUE=0 turns it off\n    if (path == VKTB_CPU && !storage && bytes && VKA_ENV("PNL_TBUF_OPAQUE", 1) && !vka_tex_gw_read(addr, bytes, NULL)) {\n        int np = viewable ? VKTB_PLACE : run >= bytes && g_tbuf_disp ? VKTB_GPU : VKTB_CPU;\n        if (np != VKTB_CPU) { static _Atomic int nl; if (atomic_fetch_add(&nl, 1) < 16) VLOG("PNL tbuf: shader %016llx binding %u: the texel buffer at %#llx (%llu bytes) has GPU stores not done over it: read %s, not the CPU\'s stale copy",\n                                  (unsigned long long)sh->key, r->binding, (unsigned long long)addr, (unsigned long long)bytes, np == VKTB_PLACE ? "in place" : "through a copy made on the GPU");\n                              path = np; if (path == VKTB_PLACE && g_tbuf_disp) vka_disp_settle(g_cb); }\n    }\n#endif\n'),
    # Giving back placed memory: one mremap, not fresh zero pages and a copy (a window where the game saw zeros / lost writes)
    ("dm/gfx/vk_android/vka_mem.c",
     '    } else {\n        void *dst = sw_mmap_fixed(s.lo, n);\n        if (dst == MAP_FAILED) {\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): the copy moved over the range in one mremap, as the swap\'s design says (vka_mem.c\'s head): readers see the old\n    // pages or the new ones, never zeros. The sparse copy-back below maps fresh zero pages read-write over the range first and copies the bytes in after, so a game\n    // thread that had the freed pool\'s memory back meanwhile read zeros or had its writes overwritten (FINAL FANTASY RESONANCE after each battle: hundreds of\n    // give-backs, then its render thread followed a garbage pointer; shader keys hashed from half-copied code). Off by default (v1.3.55 lost the drawing of the world with it on the Thor): PNL_UNPLACE_REMAP=1 tries it\n    } else if (getenv("PNL_UNPLACE_REMAP") && mremap(t, n, n, MREMAP_MAYMOVE | MREMAP_FIXED, (void *)s.lo) == (void *)s.lo) {\n        plat_mem_name_guest((void *)s.lo, n);\n        { static _Atomic int nl; if (!atomic_fetch_add(&nl, 1)) VLOG("PNL: pool memory given back by moving its copy over the range in one mremap"); }\n#endif\n    } else {\n        void *dst = sw_mmap_fixed(s.lo, n);\n        if (dst == MAP_FAILED) {\n'),
    # Placed memory parked when its pool goes, given back later (a game that remakes pools over the same memory: no swap)
    ("dm/gfx/vk_android/vka_mem.c",
     'static void uncover(seglist *l, segvec *v) {\n    for (int j = 0; j < l->n; j++) { int k = sg_find(l->lo[j]); if (k >= 0 && g_sg[k].lo == l->lo[j] && --g_sg[k].refs <= 0) detach(k, v); }\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): segments no pool needs are parked (left placed, in the table with no references) and given back\n// oldest first once more than PNL_PARK_MB are parked (default 0, off: with 256 the text of FINAL FANTASY RESONANCE drew as blocks, its glyphs not uploaded again). FINAL FANTASY RESONANCE makes and finalizes pools all the time\n// (13,500 give-backs, 19 GB swapped in 5 minutes), mostly over the same memory again: cover() takes a parked segment back with a reference, no swap at all, and\n// fewer swaps run under the game\'s threads (its crashes came during them)\nstatic struct { uintptr_t lo; size_t n; } *g_park; static int g_npark, g_parkcap, g_park0; static size_t g_park_bytes; static long g_park_max = -1; static uint64_t g_park_n; uint64_t pnl_park_reused;\nstatic void park_reap(segvec *v) {\n    while (g_park0 < g_npark && g_park_bytes > (size_t)g_park_max) {\n        uintptr_t lo = g_park[g_park0].lo; g_park_bytes -= g_park[g_park0].n; g_park0++;\n        int k = sg_find(lo); if (k >= 0 && g_sg[k].lo == lo && g_sg[k].refs <= 0) detach(k, v);\n    }\n    if (g_park0 > 64 && g_park0 * 2 > g_npark) { memmove(g_park, g_park + g_park0, (size_t)(g_npark - g_park0) * sizeof *g_park); g_npark -= g_park0; g_park0 = 0; }\n}\nstatic int park(int k) {\n    if (g_park_max < 0) { const char *e = getenv("PNL_PARK_MB"); g_park_max = (e && *e ? atol(e) : 0) << 20; }\n    size_t n = g_sg[k].hi - g_sg[k].lo;\n    if (!g_park_max || g_sg[k].fd_alias || n > (size_t)g_park_max / 2 || (atomic_load(&g_nhole) && vkh_over(&g_hole, g_sg[k].lo, g_sg[k].hi))) return 0;\n    if (g_npark == g_parkcap) { int c = g_parkcap ? g_parkcap * 2 : 256; void *q = realloc(g_park, (size_t)c * sizeof *g_park); if (!q) return 0; g_park = q; g_parkcap = c; }\n    g_sg[k].refs = 0; g_park[g_npark].lo = g_sg[k].lo; g_park[g_npark++].n = n; g_park_bytes += n;\n    if (!(g_park_n++ % 4096)) VLOG("PNL: placed memory parked when its pool goes: %llu parked, %llu taken again by a new pool, %.1f MiB parked now (PNL_PARK_MB %ld)",\n                                 (unsigned long long)g_park_n, (unsigned long long)pnl_park_reused, g_park_bytes / 1048576.0, g_park_max >> 20);\n    return 1;\n}\nstatic void uncover(seglist *l, segvec *v) {\n    for (int j = 0; j < l->n; j++) { int k = sg_find(l->lo[j]); if (k >= 0 && g_sg[k].lo == l->lo[j] && --g_sg[k].refs <= 0 && !park(k)) detach(k, v); }\n    park_reap(v);\n#else\nstatic void uncover(seglist *l, segvec *v) {\n    for (int j = 0; j < l->n; j++) { int k = sg_find(l->lo[j]); if (k >= 0 && g_sg[k].lo == l->lo[j] && --g_sg[k].refs <= 0) detach(k, v); }\n#endif\n'),
    ("dm/gfx/vk_android/vka_mem.c",
     '            if (!sl_has(l, g_sg[k].lo)) { pthread_rwlock_wrlock(&g_rw); g_sg[k].refs++; pthread_rwlock_unlock(&g_rw); sl_add(l, g_sg[k].lo); }\n',
     '#ifdef PEANUTS_LINUX\n            { extern uint64_t pnl_park_reused; if (!sl_has(l, g_sg[k].lo) && g_sg[k].refs <= 0) pnl_park_reused++; }   // PNL: a parked segment taken again (above)\n#endif\n            if (!sl_has(l, g_sg[k].lo)) { pthread_rwlock_wrlock(&g_rw); g_sg[k].refs++; pthread_rwlock_unlock(&g_rw); sl_add(l, g_sg[k].lo); }\n'),
    # Giving back placed memory with no access until its bytes are in (no window of zeros / lost writes)
    ("dm/gfx/vk_android/vka_mem.c",
     'static void unplace(const seg_t *sp) {\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): giving back without a window. The sparse copy-back maps fresh pages read-write over the range and copies the bytes in after:\n// meanwhile every thread sees zeros there and its writes are overwritten by the copy (the swap\'s fault hook waits only for faults). The longer a game runs, the more\n// give-backs, the more of its memory hit: shader code hashed half-copied ("not in the shader library" with new keys each run), particles and meshes exploding, crashes.\n// Here the bytes go into a memfd first and the memfd is mapped over the range in one mmap: a thread sees the old\n// mapping (the driver keeps the range reserved with no access: it waits in the swap fault hook) or the new one with every byte (/proc/self/mem refused writes on the Thor). PNL_UNPLACE_OPEN=1: as before. 0 = not done (the caller\'s way)\nstatic int pnl_unplace_hidden(uintptr_t lo, size_t n, const uint8_t *t, const uint64_t *nz, size_t nz_cnt) {\n    { extern _Atomic uint64_t pnl_watch_addr __attribute__((weak)); uint64_t wa = &pnl_watch_addr ? atomic_load(&pnl_watch_addr) : 0;\n      if (wa >= lo && wa < lo + n) { static _Atomic int nw; if (atomic_fetch_add(&nw, 1) < 8) VLOG(\"PNL: the watched shader code %#llx: its pool memory %#llx+%#zx is given back now (a remap: the watch stops seeing writes there)\", (unsigned long long)wa, (unsigned long long)lo, n); } }\n    static int off = -1; if (off < 0) off = getenv(\"PNL_UNPLACE_OPEN\") != NULL;\n    if (off) return 0;\n    int fd = memfd_create(\"pnl-guest\", MFD_CLOEXEC);\n    if (fd < 0) { static int nr; if (!nr++) VRED(\"PNL: giving back pool memory: memfd_create failed (%s): copied in after the map, as before\", strerror(errno)); return 0; }\n    if (ftruncate(fd, (off_t)n)) { close(fd); return 0; }\n    size_t np = n >> 12;\n#define PNL_NZ(i) (!nz || (nz[(i) >> 6] >> ((i) & 63) & 1))\n    for (size_t i = 0; nz_cnt && i < np;) {\n        if (!PNL_NZ(i)) { i++; continue; }\n        size_t j = i; while (j < np && PNL_NZ(j)) j++;\n        size_t len = (j - i) << 12, d = 0;\n        while (d < len) { ssize_t w = pwrite(fd, t + (i << 12) + d, len - d, (off_t)((i << 12) + d)); if (w <= 0) { close(fd); return 0; } d += (size_t)w; }\n        i = j;\n    }\n#undef PNL_NZ\n    long r = syscall(__NR_mmap, lo, n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);\n    close(fd);\n    if (r == -1 || r != (long)lo) { static int nr; if (!nr++) VRED(\"PNL: giving back pool memory: the map of its bytes failed (%s): copied in after the map, as before\", strerror(errno)); return 0; }\n    { static int nl; if (!nl++) VLOG(\"PNL: pool memory given back with its bytes in one map (memfd): no thread sees zeros or loses a write\"); }\n    return 1;\n}\n#endif\nstatic void unplace(const seg_t *sp) {\n'),
    ("dm/gfx/vk_android/vka_mem.c",
     '    } else {\n        void *dst = sw_mmap_fixed(s.lo, n);\n        if (dst == MAP_FAILED) {\n',
     '#ifdef PEANUTS_LINUX\n    } else if (pnl_unplace_hidden(s.lo, n, t, nz, nz_cnt)) {\n        munmap(t, n);\n#endif\n    } else {\n        void *dst = sw_mmap_fixed(s.lo, n);\n        if (dst == MAP_FAILED) {\n'),
    # A shader key the library lacks made again from the code as the GPU sees it (code written after SetShaders)
    ('dm/gfx/nvn/hle_nvn.c',
     'typedef struct { uint8_t key[6][8]; uint8_t ok; const prog_t *owner; } prog_keys_t;\n',
     "#ifdef PEANUTS_LINUX   // PNL: the key's hash state after the control section, and the code's place, so a key can be made again from the code (nvn_prog_rekey)\ntypedef struct { uint8_t key[6][8]; uint8_t ok; const prog_t *owner; plat_sha256_t pnl_ctx[6]; uint64_t pnl_code[6]; uint32_t pnl_ncode[6]; uint8_t pnl_ok; } prog_keys_t;\n#else\ntypedef struct { uint8_t key[6][8]; uint8_t ok; const prog_t *owner; } prog_keys_t;\n#endif\n"),
    ('dm/gfx/nvn/hle_nvn.c',
     "// PEANUTS: the Android replay notes what a shader's control section says it captures by transform feedback (vka_tf.c), where the shader's key is made: the section\n",
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): a shader\'s key is a hash of its control section and its code, made at SetShaders. A game that writes the code after SetShaders\n// (or has a GPU copy put it there) got a key from bytes that were not the shader\'s: "not in the shader library" with new keys every run, the draws skipped (models\n// that vanish). The hash state after the control section is kept, and a key the library lacks is made again from the code as the GPU will see it (vka_tex_gw_read:\n// guest memory with the GPU writes still to come over it) at the draw\n__attribute__((weak)) int vka_tex_gw_read(uint64_t addr, uint64_t n, void *out);\n__attribute__((weak)) void dm_gfx_ctl_env(const char *key, const char *val);\n_Atomic uint64_t pnl_watch_addr;   // PNL: the watched shader code (vka_mem.c says when its pool memory is given back)\nstatic void pnl_ctx_save(const NVNshaderData *sd, prog_keys_t *k, int i) {\n    uint32_t ncode = 0, nctl;\n    k->pnl_ok &= (uint8_t)~(1u << i);\n    if (!sd->control) return;\n    nvn_ctl_lens(sd->control, &nctl, &ncode);\n    if (!(sd->data && ncode && ncode < (1u << 24))) return;\n    plat_sha256_t hc; plat_sha256_init(&hc);\n    if (nvn2_ctl(sd->control)) { uint8_t ctl[NVN2_KEY_CTL]; memcpy(ctl, sd->control, NVN2_KEY_CTL); memset(ctl + 0x30, 0, 4); plat_sha256_update(&hc, ctl, NVN2_KEY_CTL); }\n    else if (DM_GAME_SHADER_KEY_SKIP_LEN && DM_GAME_SHADER_KEY_SKIP_OFF + DM_GAME_SHADER_KEY_SKIP_LEN <= nctl) {\n        uint8_t ctl[0x880]; memcpy(ctl, sd->control, nctl); memset(ctl + DM_GAME_SHADER_KEY_SKIP_OFF, 0, DM_GAME_SHADER_KEY_SKIP_LEN); plat_sha256_update(&hc, ctl, nctl);\n    } else plat_sha256_update(&hc, sd->control, nctl);\n    k->pnl_ctx[i] = hc; k->pnl_code[i] = sd->data; k->pnl_ncode[i] = ncode; k->pnl_ok |= (uint8_t)(1u << i);\n}\nint nvn_prog_rekey(const prog_t *p, unsigned st, uint8_t key[8]) {\n    if (st >= p->nstage || st >= 6) return 0;\n    prog_keys_t *k = pk_get(p, 0);\n    if (!k || !(k->pnl_ok >> st & 1)) return 0;\n    uint64_t a = k->pnl_code[st]; uint32_t n = k->pnl_ncode[st];\n    uint8_t *b = malloc(n); if (!b) return 0;\n    int got = vka_tex_gw_read && vka_tex_gw_read(a, n, b), via_gw = got;\n    if (!got && nvn_shader_code_readable(a, n)) { memcpy(b, (const void *)(uintptr_t)a, n); got = 1; }\n    if (!got) { free(b); return 0; }\n    int cpu_same = -1; size_t ndiff = 0, fdiff = 0;   // PNL: with GPU writes overlaid (via_gw), is the CPU copy still the shader the key was made from, and how many bytes differ\n    if (via_gw && nvn_shader_code_readable(a, n)) { const uint8_t *c = (const uint8_t *)(uintptr_t)a; for (size_t i = 0; i < n; i++) if (c[i] != b[i]) { if (!ndiff++) fdiff = i; }\n      plat_sha256_t h2 = k->pnl_ctx[st]; plat_sha256_update(&h2, c, n); uint8_t m2[32]; plat_sha256_final(m2, &h2); cpu_same = !memcmp(m2, k->key[st], 8); }\n    plat_sha256_t hc = k->pnl_ctx[st]; plat_sha256_update(&hc, b, n); free(b);\n    uint8_t md[32]; plat_sha256_final(md, &hc);\n    if (!memcmp(md, k->key[st], 8)) return 0;\n    { static _Atomic int nd; if (atomic_fetch_add(&nd, 1) < 32) fprintf(stderr, \"[dm] PNL: shader code %#llx (%u bytes) read %s: the CPU bytes %s; %zu bytes differ from the CPU bytes, the first at +%#zx\\n\", (unsigned long long)a, n,\n        via_gw ? \"with GPU writes still to come laid over it\" : \"from memory\", cpu_same < 0 ? \"not compared\" : cpu_same ? \"still give the old key (only the coming GPU writes changed it)\" : \"changed too\", ndiff, fdiff); }\n    { extern void pnl_gw_dump(uint64_t, uint64_t) __attribute__((weak)); static _Atomic int ng; { uint64_t z = 0; atomic_compare_exchange_strong(&pnl_watch_addr, &z, a); }   /* PNL: the first such code is watched: a give-back of its pool memory says so (vka_mem.c) */\n      if (pnl_gw_dump && atomic_fetch_add(&ng, 1) < 6) { extern void pnl_pev_dump(uint64_t, uint64_t); extern void pnl_trap_arm(uint64_t, uint64_t) __attribute__((weak)); if (pnl_trap_arm) pnl_trap_arm(a, a + n); fprintf(stderr, \"[dm] PNL: pools made and finalized over that shader code, newest first:\\n\"); pnl_pev_dump(a, a + n); fprintf(stderr, \"[dm] PNL: GPU writes recorded over that shader code:\\n\"); pnl_gw_dump(a, a + n); } }\n    { static _Atomic int armed; const char *w = getenv(\"PNL_WATCH_SHADER\");   // PNL: a write watch (probe.c DM_PROBE_WATCH, needs DM_DEVTOOLS=1) on this code, to name who writes it next\n      if (w && atoi(w) > 0 && dm_gfx_ctl_env && !atomic_exchange(&armed, 1)) { char wb[48]; snprintf(wb, sizeof wb, \"%llx+8\", (unsigned long long)a); dm_gfx_ctl_env(\"DM_PROBE_WATCH\", wb); atomic_store(&pnl_watch_addr, a);\n        fprintf(stderr, \"[dm] PNL: shader code at %#llx (%u bytes) changed after SetShaders: write watch asked for it\\n\", (unsigned long long)a, n); } }\n    memcpy(k->key[st], md, 8); memcpy(key, md, 8);\n    return 1;\n}\n#endif\n// PEANUTS: the Android replay notes what a shader\'s control section says it captures by transform feedback (vka_tf.c), where the shader\'s key is made: the section\n'),
    ('dm/gfx/nvn/hle_nvn.c',
     '        if (keys_hash(&sd[i], 1, k->key[i])) { k->ok |= (uint8_t)(1u << i); nvn_tf_ctl_note(k->key[i], sd[i].control); /* PEANUTS: transform feedback layout (above) */ }\n',
     '        if (keys_hash(&sd[i], 1, k->key[i])) { k->ok |= (uint8_t)(1u << i); nvn_tf_ctl_note(k->key[i], sd[i].control); /* PEANUTS: transform feedback layout (above) */ }\n#ifdef PEANUTS_LINUX\n        pnl_ctx_save(&sd[i], k, i);   // PNL: (nvn_prog_rekey)\n#endif\n'),
    ('dm/gfx/vk_android/vka_shader.c',
     "        const vka_shlib *L; const dmsh_vk_entry *en = lib_find(key, &L);   // PEANUTS: or a mod's library (lib_find)\n        if (!en) {\n            out->bad |= VKA_BAD_MISSING;\n",
     '        const vka_shlib *L; const dmsh_vk_entry *en = lib_find(key, &L);   // PEANUTS: or a mod\'s library (lib_find)\n#ifdef PEANUTS_LINUX   // PNL: a key the library lacks, made again from the code as the GPU will see it (hle_nvn.c nvn_prog_rekey); still missing: not kept, tried again at the next draw\n        if (!en) { extern int nvn_prog_rekey(const prog_t *, unsigned, uint8_t *); uint8_t md2[8];\n            if (nvn_prog_rekey(p, i, md2)) { uint64_t k2 = vka_shlib_key(md2); const dmsh_vk_entry *e2 = lib_find(k2, &L);\n                static _Atomic int nk; if (atomic_fetch_add(&nk, 1) < 16) VLOG("PNL: program serial %llu stage %u: its code changed after SetShaders: key %016llx -> %016llx (%s)", (unsigned long long)p->serial, i, (unsigned long long)key, (unsigned long long)k2, e2 ? "in the library" : "not in it either");\n                key = k2; en = e2; }\n            if (!en) pnl_miss = 1; }\n#endif\n        if (!en) {\n            out->bad |= VKA_BAD_MISSING;\n'),
    ('dm/gfx/vk_android/vka_shader.c',
     '    for (unsigned i = 0; i < p->nstage && i < 6; i++) {   // (a program has at most 6 shaders: hle_nvn.c nvnProgramSetShaders)\n        uint8_t md[8];\n',
     '#ifdef PEANUTS_LINUX\n    int pnl_miss = 0;\n#endif\n    for (unsigned i = 0; i < p->nstage && i < 6; i++) {   // (a program has at most 6 shaders: hle_nvn.c nvnProgramSetShaders)\n        uint8_t md[8];\n'),
    ('dm/gfx/vk_android/vka_shader.c',
     "    vka_prog_put(p->serial, out);\n    return 1;\n}\n// A task / mesh shader's base words",
     "#ifdef PEANUTS_LINUX\n    if (!pnl_miss)\n#endif\n    vka_prog_put(p->serial, out);\n    return 1;\n}\n// A task / mesh shader's base words"),
    # No CPU-cached host-visible memory at all with DM_VK_GUEST_UNCACHED=1 (staging and readback too)
    ("dm/gfx/vk_android/vka_dev.c",
     'uint32_t vka_mem_type(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid) {\n    for (uint32_t i = 0; i < V.memp.memoryTypeCount; i++)\n',
     'uint32_t vka_mem_type(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid) {\n#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): with DM_VK_GUEST_UNCACHED=1 (the Linux default) no CPU-cached host-visible type at all: on the Thor\n    // (mainline msm + Turnip) the cached "coherent" type is not coherent. The guest pools were moved off it, but the staging blocks (the copies of the CPU\'s texel\n    // buffers, uniforms, expanded indices, instance tables) and the readback buffers still took it: what the CPU wrote reached the GPU stale (text and sprites\n    // scrambled, models spiking and flickering, in every game). Asked for HOST_CACHED: none, so every caller takes its fallback without it\n    { static int unc = -1; if (unc < 0) { const char *e = getenv("DM_VK_GUEST_UNCACHED"); unc = e && atoi(e) && !getenv("PNL_STAGING_CACHED"); }\n      if (unc && (want & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) return UINT32_MAX;\n      if (unc && (want & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) avoid |= VK_MEMORY_PROPERTY_HOST_CACHED_BIT; }\n#endif\n    for (uint32_t i = 0; i < V.memp.memoryTypeCount; i++)\n'),
    # (the bounds' declaration first)
    ("dm/host/hle_svc.c",
     'static void map_add(uint64_t b, uint64_t n, uint64_t src, uint32_t st) {   // caller holds g_map_lock\n',
     "#ifdef PEANUTS_LINUX\nstatic _Atomic uint64_t g_pnl_src_lo = UINT64_MAX, g_pnl_src_hi;   // PNL: the live MapMemory sources' bounds (dm_map_source_freed)\n#endif\nstatic void map_add(uint64_t b, uint64_t n, uint64_t src, uint32_t st) {   // caller holds g_map_lock\n"),
    # A thread stack's MapMemory source freed before its UnmapMemory: nothing copied back (glibc reuses the block at once)
    # PNL: freed Unreal heap blocks held back before glibc scrambles them (use-after-free reads by the game); no moving glibc realloc
    ('dm/host/hle_uemalloc.c',
     'static void release(void *p) { if (p) { check_freed(p, "freed"); used(-(int64_t)plat_malloc_size(p)); plat_zone_free(g_zone, p); } }\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): freed blocks are held back a while before they go to glibc. glibc\'s free writes a mangled list pointer and a random key over the\n// first 16 bytes of a small block at once (tcache safe-linking); Android\'s Scudo (where Peanuts is made) leaves a freed block\'s bytes alone, and the Switch\'s own\n// allocator puts valid pointers there. Unreal reads objects that another thread has just freed (FINAL FANTASY RESONANCE\'s render thread, main+0x164d8fc: its pointer\n// was the tcache word, e.g. 0xfffdbe0cb = the block\'s address >> 12, beside the tcache key; null + 0x104 the crash, again and again, and garbage list sizes), so on\n// Linux those reads met a scrambled block. Now a freed block keeps its bytes for PNL_UE_QUARANTINE_MS (default 3000; 0 = free at once), at most PNL_UE_QUARANTINE_MB held (default 1024; 512 let shader code and vertex data be reused under the game during loads)\n#include <pthread.h>\n#include <time.h>\nvoid dm_map_source_freed(uint64_t addr, uint64_t size);\ntypedef struct { void *p; size_t z; uint64_t t; } pnl_q_ent;\n#define PNL_QCAP (1u << 23)   /* 8M blocks (192 MB of address space, touched as used) */\nstatic pnl_q_ent *g_pnlq; static uint32_t g_pnlq_h, g_pnlq_t; static size_t g_pnlq_bytes; static pthread_mutex_t g_pnlq_mu = PTHREAD_MUTEX_INITIALIZER;\nstatic uint64_t pnl_q_ms(void) { static int v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MS"); v = e ? atoi(e) : 3000; if (v < 0) v = 0; } return (uint64_t)v; }\nstatic uint64_t g_pnlq_forced, g_pnlq_forced_n, g_pnlq_minage = UINT64_MAX, g_pnlq_logt; static size_t g_pnlq_peak;\nstatic size_t pnl_q_cap(void) { static long v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MB"); v = e && atol(e) > 0 ? atol(e) : 1024; } return (size_t)v << 20; }\nstatic uint64_t pnl_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC_COARSE, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }\nstatic void pnl_quarantine(void *p, size_t z) {\n    uint64_t ms = pnl_q_ms();\n    if (!ms) { plat_zone_free(g_zone, p); return; }\n    void *out[64]; int no = 0; uint64_t now = pnl_now_ms();\n    pthread_mutex_lock(&g_pnlq_mu);\n    if (!g_pnlq) {\n        g_pnlq = calloc(PNL_QCAP, sizeof *g_pnlq);\n        if (!g_pnlq) { pthread_mutex_unlock(&g_pnlq_mu); plat_zone_free(g_zone, p); return; }\n        LOG("PNL: Unreal heap: freed blocks keep their bytes for %llu ms before glibc reuses them (PNL_UE_QUARANTINE_MS)", (unsigned long long)ms);\n    }\n    if (g_pnlq_t - g_pnlq_h == PNL_QCAP) { pnl_q_ent *e = &g_pnlq[g_pnlq_h & (PNL_QCAP - 1)]; g_pnlq_forced++; g_pnlq_forced_n++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlq_h++; }\n    g_pnlq[g_pnlq_t & (PNL_QCAP - 1)] = (pnl_q_ent){p, z, now}; g_pnlq_t++; g_pnlq_bytes += z; if (g_pnlq_bytes > g_pnlq_peak) g_pnlq_peak = g_pnlq_bytes;\n    while (no < 64 && g_pnlq_h != g_pnlq_t) {\n        pnl_q_ent *e = &g_pnlq[g_pnlq_h & (PNL_QCAP - 1)];\n        if (now - e->t < ms && g_pnlq_bytes <= pnl_q_cap()) break;\n        if (now - e->t < ms) { g_pnlq_forced++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; }\n        out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlq_h++;\n    }\n    if (now - g_pnlq_logt >= 60000) {\n        if (g_pnlq_logt) LOG("PNL: Unreal heap quarantine: %.0f MiB held (cap %zu MiB, PNL_UE_QUARANTINE_MB), %llu blocks let go early by the cap in the last minute (%llu of them by the count, the youngest %llu ms old), at most %.0f MiB held",\n                             g_pnlq_bytes / 1048576.0, pnl_q_cap() >> 20, (unsigned long long)g_pnlq_forced, (unsigned long long)g_pnlq_forced_n, (unsigned long long)(g_pnlq_forced ? g_pnlq_minage : 0), g_pnlq_peak / 1048576.0);\n        g_pnlq_logt = now; g_pnlq_forced = g_pnlq_forced_n = 0; g_pnlq_minage = UINT64_MAX; g_pnlq_peak = g_pnlq_bytes;\n    }\n    pthread_mutex_unlock(&g_pnlq_mu);\n    for (int i = 0; i < no; i++) plat_zone_free(g_zone, out[i]);\n}\nstatic void release(void *p) { if (p) { check_freed(p, "freed"); size_t z = plat_malloc_size(p); dm_map_source_freed((uint64_t)(uintptr_t)p, z); used(-(int64_t)z); pnl_quarantine(p, z); } }\n#else\nstatic void release(void *p) { if (p) { check_freed(p, "freed"); used(-(int64_t)plat_malloc_size(p)); plat_zone_free(g_zone, p); } }\n#endif\n'),
    ('dm/host/hle_uemalloc.c',
     '    if (a == 16) { void *q = plat_zone_realloc(g_zone, p, malloc16_size(n)); if (q) used((int64_t)plat_malloc_size(q) - (int64_t)old); return q; }   // PEANUTS(upstream-candidate): #455\n',
     '#ifdef PEANUTS_LINUX   // PNL: no glibc realloc: a block it moves is freed at once (scrambled, see release); grown or much shrunk, a new block and the old one held back\n    if (a == 16) { size_t want = malloc16_size(n); if (old >= want && want >= old / 2) return p;\n        void *q = alloc(n, a); if (!q) return NULL; memcpy(q, p, old < n ? old : n); release(p); return q; }\n#else\n    if (a == 16) { void *q = plat_zone_realloc(g_zone, p, malloc16_size(n)); if (q) used((int64_t)plat_malloc_size(q) - (int64_t)old); return q; }   // PEANUTS(upstream-candidate): #455\n#endif\n'),
    ('dm/host/hle_svc.c',
     "// Diagnostic (hle_uemalloc.c, DM_UE_FREE_CHECK): [addr, addr+size) overlaps the source of a live MapMemory (a moved thread stack); its source's base and size in *s, *n\n",
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): the SDK moves a new thread\'s stack from the Unreal heap into the stack region (MapMemory) and back at its end (UnmapMemory copies\n// it over the source). A game that frees the source block before that (FINAL FANTASY RESONANCE\'s movie and loader threads) had the old stack written over memory\n// the heap had given to something else: glibc hands a freed block out again at once (Android\'s Scudo seldom does), and the game followed garbage pointers in its\n// render thread after cutscenes and battles, more the longer it ran. Ranges freed under a live mapping are noted, and their UnmapMemory copies nothing back\nstatic struct { uint64_t lo, hi; } g_pnl_freed[128]; static int g_pnl_nfreed;\nvoid dm_map_source_freed(uint64_t addr, uint64_t size) {\n    if (!size || addr + size <= atomic_load_explicit(&g_pnl_src_lo, memory_order_relaxed) || addr >= atomic_load_explicit(&g_pnl_src_hi, memory_order_relaxed)) return;\n    pthread_mutex_lock(&g_map_lock);\n    for (int i = 0; i < g_nmap; ++i)\n        if (g_map[i].state == 0x0B && addr < g_map[i].src + g_map[i].size && g_map[i].src < addr + size) {\n            if (g_pnl_nfreed < 128) { g_pnl_freed[g_pnl_nfreed].lo = addr; g_pnl_freed[g_pnl_nfreed].hi = addr + size; g_pnl_nfreed++; }\n            static _Atomic int nl; if (atomic_fetch_add(&nl, 1) < 16)\n                LOG("PNL: heap block %#llx +%#llx freed while it is the source of MapMemory %#llx +%#llx: its UnmapMemory will not copy back over it", (unsigned long long)addr, (unsigned long long)size, (unsigned long long)g_map[i].src, (unsigned long long)g_map[i].size);\n            break;\n        }\n    pthread_mutex_unlock(&g_map_lock);\n}\nstatic int pnl_src_freed(uint64_t src, uint64_t size) {   // g_map_lock held: the records over it go\n    int hit = 0;\n    for (int j = 0; j < g_pnl_nfreed;) if (src < g_pnl_freed[j].hi && g_pnl_freed[j].lo < src + size) { hit = 1; g_pnl_freed[j] = g_pnl_freed[--g_pnl_nfreed]; } else j++;\n    return hit;\n}\n#endif\n// Diagnostic (hle_uemalloc.c, DM_UE_FREE_CHECK): [addr, addr+size) overlaps the source of a live MapMemory (a moved thread stack); its source\'s base and size in *s, *n\n'),
    ('dm/host/hle_svc.c',
     '    g_map[g_nmap++] = (typeof(g_map[0])){b, n, src, st};\n',
     '    g_map[g_nmap++] = (typeof(g_map[0])){b, n, src, st};\n#ifdef PEANUTS_LINUX\n    if (st == 0x0B) { if (src < atomic_load(&g_pnl_src_lo)) atomic_store(&g_pnl_src_lo, src); if (src + n > atomic_load(&g_pnl_src_hi)) atomic_store(&g_pnl_src_hi, src + n); }   // PNL (dm_map_source_freed)\n#endif\n'),
    ('dm/host/hle_svc.c',
     '        dm_guest_write_prepare((void *)src, size);\n        memcpy((void *)src, (void *)dst, size);\n        map_del(k - 1);\n',
     '#ifdef PEANUTS_LINUX\n        if (pnl_src_freed(src, size)) { static _Atomic int nl; if (atomic_fetch_add(&nl, 1) < 16) LOG("PNL: UnmapMemory %#llx -> %#llx +%#llx: its source was freed meanwhile: nothing copied back", (unsigned long long)dst, (unsigned long long)src, (unsigned long long)size); }\n        else\n#endif\n        { dm_guest_write_prepare((void *)src, size);\n        memcpy((void *)src, (void *)dst, size); }\n        map_del(k - 1);\n'),
    ('dm/gfx/vk_android/vka_tex.c',
     'static void gw_add(int kind, uint64_t dst, uint64_t n, uint64_t src, uint32_t value, const void *data) {\n    if (kind != GW_UPDATE)',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): the last 16384 writes into guest memory that the replay recorded for the GPU (copies, fills, updates, storage buffer and texel buffer\n// stores), with the frame and the caller, so a crash over game data in GPU-visible memory can name the GPU writes that landed near it (crash.c, pnl_gw_dump)\n#include <dlfcn.h>\ntypedef struct { uint64_t dst, n, frame, src; const void *ra; uint32_t value; uint8_t kind; } pnl_gwr;\n#define PNL_GWR 16384\nstatic pnl_gwr g_pnl_gwr[PNL_GWR]; static _Atomic uint64_t g_pnl_gwn;\nuint64_t vka_frame(void);\nstatic void pnl_gwr_note(int kind, uint64_t dst, uint64_t n, uint64_t src, uint32_t value, const void *ra) {\n    uint64_t i = atomic_fetch_add_explicit(&g_pnl_gwn, 1, memory_order_relaxed); pnl_gwr *e = &g_pnl_gwr[i % PNL_GWR];\n    e->dst = dst; e->n = n; e->src = src; e->value = value; e->kind = (uint8_t)kind; e->ra = ra; e->frame = vka_frame();\n}\nvoid pnl_gw_dump(uint64_t lo, uint64_t hi) {\n    static const char *kn[] = {"copy", "fill", "update", "store"};\n    uint64_t t = atomic_load(&g_pnl_gwn); int shown = 0;\n    fprintf(stderr, "[dm]   (the replay is at frame %llu)\\n", (unsigned long long)vka_frame());\n    for (uint64_t k = 0; k < PNL_GWR && k < t && shown < 40; k++) {\n        pnl_gwr *e = &g_pnl_gwr[(t - 1 - k) % PNL_GWR];\n        if (!(e->dst < hi && e->dst + e->n > lo)) continue;\n        char sb[48] = ""; if (e->kind == 0) snprintf(sb, sizeof sb, " source %#llx", (unsigned long long)e->src);\n        Dl_info di; long off = dladdr(e->ra, &di) && di.dli_fbase ? (long)((const char *)e->ra - (const char *)di.dli_fbase) : 0;\n        fprintf(stderr, "[dm]   write #%llu frame %llu %s%s %#llx +%#llx (from +%#lx)%s\\n", (unsigned long long)(t - 1 - k), (unsigned long long)e->frame, kn[e->kind & 3],\n                e->kind == 3 && e->value == 1 ? " (texel buffer)" : "", (unsigned long long)e->dst, (unsigned long long)e->n, off, sb);\n        shown++;\n    }\n    if (!shown) fprintf(stderr, "[dm]   none in the last %d\\n", PNL_GWR);\n}\n#endif\nstatic void gw_add(int kind, uint64_t dst, uint64_t n, uint64_t src, uint32_t value, const void *data) {\n#ifdef PEANUTS_LINUX\n    pnl_gwr_note(kind, dst, n, src, value, __builtin_return_address(0));\n#endif\n    if (kind != GW_UPDATE)'),
    ('dm/host/crash.c',
     '    for (int i = 0; i < 29; i++) fprintf(stderr, "x%d=%#llx%s", i, (unsigned long long)PLAT_UC_X(uc, i), i % 6 == 5 ? "\\n" : " ");\n    fprintf(stderr, "\\n");\n',
     '    for (int i = 0; i < 29; i++) fprintf(stderr, "x%d=%#llx%s", i, (unsigned long long)PLAT_UC_X(uc, i), i % 6 == 5 ? "\\n" : " ");\n    fprintf(stderr, "\\n");\n#ifdef PEANUTS_LINUX   // PNL: registers that hold an address in the guest block: the GPU writes the replay recorded within 1 MiB of it (vka_tex.c pnl_gw_dump)\n    {   extern void pnl_gw_dump(uint64_t lo, uint64_t hi) __attribute__((weak));\n        if (pnl_gw_dump) { uint64_t done[8]; int nd = 0;\n            for (int i = 0; i < 29; i++) { uint64_t a = PLAT_UC_X(uc, i), k = a >> 21; int seen = 0;\n                if (a < 0x4000000000ull || a >= 0x4140000000ull) continue;\n                for (int j = 0; j < nd; j++) if (done[j] == k) seen = 1;\n                if (seen || nd == 8) continue; done[nd++] = k;\n                fprintf(stderr, "[dm] PNL: GPU writes recorded near x%d=%#llx, newest first:\\n", i, (unsigned long long)a);\n                pnl_gw_dump(a - 0x100000, a + 0x100000); } } }\n    {   // PNL: the code around pc and lr (to disassemble the game\'s crashing function), and the memory each guest-block register points at\n        uint64_t at[2] = {PLAT_UC_PC(uc), PLAT_UC_LR(uc)}; const char *nm[2] = {"pc", "lr"};\n        for (int j = 0; j < 2; j++) { uint32_t w[96]; uint64_t base = (at[j] & ~3ull) - (j ? 0x80 : 0x140);\n            if (plat_mem_read(base, w, sizeof w)) continue;\n            fprintf(stderr, "[dm] PNL: code at %s-%#x:", nm[j], j ? 0x80 : 0x140);\n            for (int i = 0; i < 96; i++) fprintf(stderr, "%s%08x", i % 16 ? " " : "\\n[dm]   ", w[i]);\n            fprintf(stderr, "\\n"); }\n        for (int i = 0; i < 29; i++) { uint64_t a = PLAT_UC_X(uc, i), v[32];\n            if (a < 0x4000000000ull || a >= 0x4140000000ull || plat_mem_read(a, v, sizeof v)) continue;\n            fprintf(stderr, "[dm] PNL: 256 bytes at x%d=%#llx:", i, (unsigned long long)a);\n            for (int k = 0; k < 32; k++) fprintf(stderr, "%s%llx", k % 8 ? " " : "\\n[dm]   ", (unsigned long long)v[k]);\n            fprintf(stderr, "\\n"); } }\n#endif\n'),
    ('dm/host/hle_uemalloc.c',
     'static plat_zone_t *g_zone;\n',
     "static plat_zone_t *g_zone;\n#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): each Unreal block sits after a header of its own (16 bytes, or its alignment), so glibc's free writes its free-list words (tcache\n// next and key) into the header, not into the block. Android's Scudo keeps its chunk header before the block in the same way and leaves a freed block's bytes alone;\n// FINAL FANTASY RESONANCE's render thread reads objects other threads have freed (main+0x164d8fc: null + 0x104, a heap object whose first word was glibc's tcache\n// word), which on glibc met the free-list words in the block. The header's last word holds its size, read before the block is freed\n#include <malloc.h>\nstatic void *pnl_hz_alloc(size_t a, size_t n) {\n    if (n >= 0x10000 && a < 0x10000) a = 0x10000;   // as nxnative\'s newer hle_uemalloc.c: Unreal\'s own allocator gives blocks of 64 KiB and more a 64 KiB-aligned base, and code masks an interior pointer to it (Wwise there)\n    size_t h = a < 16 ? 16 : a; void *b = NULL;\n    if (h == 16) b = malloc(n + 16); else if (posix_memalign(&b, h, n + h)) b = NULL;\n    if (!b) return NULL;\n    uint8_t *p = (uint8_t *)b + h; ((uint64_t *)p)[-1] = h; return p;\n}\nstatic void *pnl_hz_base(const void *p) { return (uint8_t *)p - ((const uint64_t *)p)[-1]; }\nstatic size_t pnl_hz_size(const void *p) { return malloc_usable_size(pnl_hz_base(p)) - ((const uint64_t *)p)[-1]; }\nstatic void pnl_hz_free(void *p) { free(pnl_hz_base(p)); }\n#define plat_zone_malloc(z, n) ((void)(z), pnl_hz_alloc(16, (n)))\n#define plat_zone_memalign(z, a, n) ((void)(z), pnl_hz_alloc((a), (n)))\n#define plat_zone_free(z, p) ((void)(z), pnl_hz_free(p))\n#define plat_malloc_size(p) pnl_hz_size(p)\n#endif\n"),
    ('dm/host/crash.c', 'static void on_crash(int sig, siginfo_t *si, void *uc_) {\n', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): FINAL FANTASY RESONANCE 1.0.1 (main 84e182f72ee1da4f) renders an object the game has already freed: its render thread loads a field of an\n// array element whose array pointer is now null (main+0x164d8fc, ldr w10, [x9, #0x5c], x9 = null + 0x38 * index; the crash at 0x104 / 0xa8 + 0x5c, again after the heap fixes).\n// A fault there is taken as the field reading 0, which the next instruction (cbz w10) treats as an element with nothing to draw: the element is skipped, the frame goes on\n// PNL_TRAP_SHADER=1 (diagnostic): the pages of shader code that changed after SetShaders are made read-only (hle_nvn.c nvn_prog_rekey), and the next write there is logged\n// with the writer\'s pc, lr, registers and frame chain (the game\'s code or the host\'s), then the pages are made writable again and the write goes on. Up to 12 writes\nstatic _Atomic uint64_t g_pnl_trap_lo, g_pnl_trap_hi; static _Atomic int g_pnl_trap_n;\nvoid pnl_trap_arm(uint64_t lo, uint64_t hi) {\n    static int on = -1; if (on < 0) { const char *e = getenv("PNL_TRAP_SHADER"); on = e && atoi(e) > 0; }\n    if (!on || atomic_load(&g_pnl_trap_n) >= 12 || atomic_load(&g_pnl_trap_hi)) return;\n    uint64_t a = lo & ~4095ull, b = (hi + 4095) & ~4095ull;\n    atomic_store(&g_pnl_trap_lo, a); atomic_store(&g_pnl_trap_hi, b);\n    if (mprotect((void *)(uintptr_t)a, b - a, PROT_READ)) { atomic_store(&g_pnl_trap_hi, 0); fprintf(stderr, "[dm] PNL trap: could not protect %#llx+%#llx\\n", (unsigned long long)a, (unsigned long long)(b - a)); return; }\n    fprintf(stderr, "[dm] PNL trap: shader code pages %#llx+%#llx made read-only: the next write there is logged\\n", (unsigned long long)a, (unsigned long long)(b - a));\n}\nstatic int pnl_trap_fault(siginfo_t *si, ucontext_t *uc, int is_write) {\n    uint64_t a = (uint64_t)(uintptr_t)si->si_addr, lo = atomic_load(&g_pnl_trap_lo), hi = atomic_load(&g_pnl_trap_hi);\n    if (!hi || a < lo || a >= hi || !is_write) return 0;\n    int k = atomic_fetch_add(&g_pnl_trap_n, 1) + 1;\n    fprintf(stderr, "[dm] PNL trap #%d: a write to shader code at %#llx (+%#llx in the trapped pages) by", k, (unsigned long long)a, (unsigned long long)(a - lo));\n    crash_off("pc", PLAT_UC_PC(uc)); crash_off("lr", PLAT_UC_LR(uc)); fprintf(stderr, "\\n[dm]  ");\n    for (int i = 0; i < 9; i++) { fprintf(stderr, " x%d=%#llx", i, (unsigned long long)PLAT_UC_X(uc, i)); }\n    fprintf(stderr, "\\n"); dm_backtrace(PLAT_UC_FP(uc));\n    { uint64_t sp = PLAT_UC_SP(uc), w[48]; if (!plat_mem_read(sp, w, sizeof w)) { fprintf(stderr, "[dm]   stack scan:"); for (int i = 0; i < 48; i++) { module_t *m = module_of((void *)(uintptr_t)w[i]); if (m) crash_off("", w[i]); } fprintf(stderr, "\\n"); } }\n    mprotect((void *)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE); atomic_store(&g_pnl_trap_hi, 0);\n    return 1;\n}\nstatic _Atomic unsigned g_pnl_skips;\nstatic int pnl_skip_fault(siginfo_t *si, ucontext_t *uc) {\n    static module_t *mm; static int st;   // 1 the build matches, -1 not\n    if (!st) { st = -1; for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) { if (!strncmp(g_mod[i].build_id, "84e182f72ee1da4f", 16) || !strncmp(g_mod[i].build_id, "84E182F72EE1DA4F", 16)) { mm = &g_mod[i]; st = 1; } break; } }\n    if (st != 1 || (uint64_t)(uintptr_t)si->si_addr >= 0x10000) return 0;\n    uint64_t pc = PLAT_UC_PC(uc), base = (uint64_t)(uintptr_t)mm->base;\n    if (pc == base + 0x165157c) {   // the same freed objects, a second place: main+0x1651540 (a leaf, no frame) fills one instance record at x2 from the object at x0, whose array\n        // pointer [x0] is now null (umaddl x12, w9, #0x38, x8; ldr d5, [x12, #0x28]: the crash at null + 0x98). The record (the caller\'s stride, [x21 + 0x1c8]) is zeroed and\n        // the leaf returns to its caller (main+0x165170c), which goes on with the next object: this object is drawn as nothing for that frame\n        uint64_t out = PLAT_UC_X(uc, 2), x21 = PLAT_UC_X(uc, 21); uint32_t st = 0; uint8_t tmp[0x400];\n        if (!plat_mem_read(x21 + 0x1c8, &st, sizeof st) && st && st <= sizeof tmp && !plat_mem_read(out, tmp, st)) memset((void *)(uintptr_t)out, 0, st);\n        PLAT_UC_PC(uc) = PLAT_UC_LR(uc);\n        static _Atomic unsigned n2; if (atomic_fetch_add(&n2, 1) == 0) { static const char m[] = "[dm] PNL: FINAL FANTASY RESONANCE: the render thread met a freed object at main+0x165157c: skipped (the first of these; not a crash)\\n"; ssize_t r = write(2, m, sizeof m - 1); (void)r; }\n        return 1;\n    }\n    if (pc != base + 0x164d8fc) return 0;\n    PLAT_UC_X(uc, 10) = 0; PLAT_UC_PC(uc) = pc + 4;\n    if (atomic_fetch_add(&g_pnl_skips, 1) == 0) { static const char m[] = "[dm] PNL: FINAL FANTASY RESONANCE: the render thread met a freed object at main+0x164d8fc: skipped (the first of these; not a crash)\\n"; ssize_t r = write(2, m, sizeof m - 1); (void)r; }\n    return 1;\n}\n#endif\nstatic void on_crash(int sig, siginfo_t *si, void *uc_) {\n'),
    ('dm/host/crash.c', '        int is_write = (int)((PLAT_UC_ESR(uc) >> 6) & 1);   // The WnR bit of ESR\n        for (int i = 0; i < g_nfault_hook; i++)', '        int is_write = (int)((PLAT_UC_ESR(uc) >> 6) & 1);   // The WnR bit of ESR\n#ifdef PEANUTS_LINUX\n        if (sig == SIGSEGV && pnl_skip_fault(si, uc)) return;\n        if (sig == SIGSEGV && pnl_trap_fault(si, uc, is_write)) return;\n#endif\n        for (int i = 0; i < g_nfault_hook; i++)'),
    ('dm/gfx/nvn/hle_nvn.c', 'NVN(nvnMemoryPoolInitialize, NVNboolean, NVNmemoryPool *p, const NVNmemoryPoolBuilder *b) {\n    const pool_builder_t *s = (const pool_builder_t *)b; pool_t *o = (pool_t *)p;\n', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): the last 8192 pool initializations and finalizations, so code that changed after SetShaders can be told apart: its pool finalized and a\n// new one made over its memory (the game moved on), or a pool over it still live while other data lands there (two allocations over one range)\ntypedef struct { uint64_t mem, size, t_us, frame; uint32_t flags; uint8_t fin; } pnl_pev;\n#define PNL_PEV 8192\nstatic pnl_pev g_pnl_pev[PNL_PEV]; static _Atomic uint64_t g_pnl_pevn;\nuint64_t vka_frame(void) __attribute__((weak));\nstatic void pnl_pev_note(const pool_t *o, int fin) {\n    if (!o->mem) return;\n    uint64_t i = atomic_fetch_add_explicit(&g_pnl_pevn, 1, memory_order_relaxed); pnl_pev *e = &g_pnl_pev[i % PNL_PEV];\n    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);\n    e->mem = (uint64_t)(uintptr_t)o->mem; e->size = o->size; e->flags = o->flags; e->fin = (uint8_t)fin; e->t_us = (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000; e->frame = vka_frame ? vka_frame() : 0;\n}\nvoid pnl_pev_dump(uint64_t lo, uint64_t hi) {\n    uint64_t t = atomic_load(&g_pnl_pevn), now; int shown = 0; struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); now = (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;\n    for (uint64_t k = 0; k < PNL_PEV && k < t && shown < 24; k++) {\n        pnl_pev *e = &g_pnl_pev[(t - 1 - k) % PNL_PEV];\n        if (!(e->mem < hi && e->mem + e->size > lo)) continue;\n        fprintf(stderr, "[dm]   %s pool %#llx+%#llx flags %#x%s, %.2f s ago (frame %llu)\\n", e->fin ? "finalized" : "made", (unsigned long long)e->mem, (unsigned long long)e->size, e->flags,\n                e->flags & NVN_MEMORY_POOL_FLAGS_SHADER_CODE ? " (shader code)" : "", (now - e->t_us) / 1e6, (unsigned long long)e->frame);\n        shown++;\n    }\n    if (!shown) fprintf(stderr, "[dm]   none of the last %d pool events touched it\\n", PNL_PEV);\n}\n#endif\nNVN(nvnMemoryPoolInitialize, NVNboolean, NVNmemoryPool *p, const NVNmemoryPoolBuilder *b) {\n    const pool_builder_t *s = (const pool_builder_t *)b; pool_t *o = (pool_t *)p;\n#ifdef PEANUTS_LINUX\n    pnl_pev_note(&(pool_t){.mem = s->mem, .size = s->size, .flags = s->flags}, 0);\n#endif\n'),
    ('dm/gfx/nvn/hle_nvn.c', 'NVN(nvnMemoryPoolFinalize, void, NVNmemoryPool *p) { ', 'NVN(nvnMemoryPoolFinalize, void, NVNmemoryPool *p) { \n#ifdef PEANUTS_LINUX\n    pnl_pev_note((const pool_t *)p, 1);\n#endif\n'),
    ('dm/host/hle_uemalloc.c', 'typedef struct { void *p; size_t z; uint64_t t; } pnl_q_ent;\n#define PNL_QCAP (1u << 23)   /* 8M blocks (192 MB of address space, touched as used) */\nstatic pnl_q_ent *g_pnlq; static uint32_t g_pnlq_h, g_pnlq_t; static size_t g_pnlq_bytes; static pthread_mutex_t g_pnlq_mu = PTHREAD_MUTEX_INITIALIZER;\nstatic uint64_t pnl_q_ms(void) { static int v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MS"); v = e ? atoi(e) : 3000; if (v < 0) v = 0; } return (uint64_t)v; }\nstatic uint64_t g_pnlq_forced, g_pnlq_forced_n, g_pnlq_minage = UINT64_MAX, g_pnlq_logt; static size_t g_pnlq_peak;\nstatic size_t pnl_q_cap(void) { static long v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MB"); v = e && atol(e) > 0 ? atol(e) : 1024; } return (size_t)v << 20; }\nstatic uint64_t pnl_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC_COARSE, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }\nstatic void pnl_quarantine(void *p, size_t z) {\n    uint64_t ms = pnl_q_ms();\n    if (!ms) { plat_zone_free(g_zone, p); return; }\n    void *out[64]; int no = 0; uint64_t now = pnl_now_ms();\n    pthread_mutex_lock(&g_pnlq_mu);\n    if (!g_pnlq) {\n        g_pnlq = calloc(PNL_QCAP, sizeof *g_pnlq);\n        if (!g_pnlq) { pthread_mutex_unlock(&g_pnlq_mu); plat_zone_free(g_zone, p); return; }\n        LOG("PNL: Unreal heap: freed blocks keep their bytes for %llu ms before glibc reuses them (PNL_UE_QUARANTINE_MS)", (unsigned long long)ms);\n    }\n    if (g_pnlq_t - g_pnlq_h == PNL_QCAP) { pnl_q_ent *e = &g_pnlq[g_pnlq_h & (PNL_QCAP - 1)]; g_pnlq_forced++; g_pnlq_forced_n++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlq_h++; }\n    g_pnlq[g_pnlq_t & (PNL_QCAP - 1)] = (pnl_q_ent){p, z, now}; g_pnlq_t++; g_pnlq_bytes += z; if (g_pnlq_bytes > g_pnlq_peak) g_pnlq_peak = g_pnlq_bytes;\n    while (no < 64 && g_pnlq_h != g_pnlq_t) {\n        pnl_q_ent *e = &g_pnlq[g_pnlq_h & (PNL_QCAP - 1)];\n        if (now - e->t < ms && g_pnlq_bytes <= pnl_q_cap()) break;\n        if (now - e->t < ms) { g_pnlq_forced++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; }\n        out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlq_h++;\n    }\n    if (now - g_pnlq_logt >= 60000) {\n        if (g_pnlq_logt) LOG("PNL: Unreal heap quarantine: %.0f MiB held (cap %zu MiB, PNL_UE_QUARANTINE_MB), %llu blocks let go early by the cap in the last minute (%llu of them by the count, the youngest %llu ms old), at most %.0f MiB held",\n                             g_pnlq_bytes / 1048576.0, pnl_q_cap() >> 20, (unsigned long long)g_pnlq_forced, (unsigned long long)g_pnlq_forced_n, (unsigned long long)(g_pnlq_forced ? g_pnlq_minage : 0), g_pnlq_peak / 1048576.0);\n        g_pnlq_logt = now; g_pnlq_forced = g_pnlq_forced_n = 0; g_pnlq_minage = UINT64_MAX; g_pnlq_peak = g_pnlq_bytes;\n    }\n    pthread_mutex_unlock(&g_pnlq_mu);\n    for (int i = 0; i < no; i++) plat_zone_free(g_zone, out[i]);\n}\n', 'typedef struct { void *p; size_t z; uint64_t t; } pnl_q_ent;\n// Two queues: small blocks (Unreal\'s objects, the ones read after their free) are held PNL_UE_QUARANTINE_MS (default 15000: at 3000 FINAL FANTASY RESONANCE still\n// wrote vertex data through freed objects into its live shader-code pool, and the floor\'s shaders were lost); blocks of PNL_UE_QUARANTINE_BIG_KB and more (default 64:\n// buffers, most of the bytes) PNL_UE_QUARANTINE_BIG_MS (default 3000), so the held memory stays near what it was\n#define PNL_QCAP (1u << 23)   /* 8M blocks a queue (192 MB of address space, touched as used) */\ntypedef struct { pnl_q_ent *e; uint32_t h, t; } pnl_qq;\nstatic pnl_qq g_pnlqq[2]; static size_t g_pnlq_bytes; static pthread_mutex_t g_pnlq_mu = PTHREAD_MUTEX_INITIALIZER; static int g_pnlq_init;\nstatic uint64_t pnl_envms(const char *n, int d) { const char *e = getenv(n); int v = e ? atoi(e) : d; return v < 0 ? 0 : (uint64_t)v; }\nstatic uint64_t pnl_q_ms(void) { static int64_t v = -1; if (v < 0) v = (int64_t)pnl_envms("PNL_UE_QUARANTINE_MS", 15000); return (uint64_t)v; }\nstatic uint64_t pnl_q_bigms(void) { static int64_t v = -1; if (v < 0) { v = (int64_t)pnl_envms("PNL_UE_QUARANTINE_BIG_MS", 3000); if ((uint64_t)v > pnl_q_ms()) v = (int64_t)pnl_q_ms(); } return (uint64_t)v; }\nstatic size_t pnl_q_bigsz(void) { static long v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_BIG_KB"); v = e && atol(e) > 0 ? atol(e) : 64; } return (size_t)v << 10; }\nstatic uint64_t g_pnlq_forced, g_pnlq_forced_n, g_pnlq_minage = UINT64_MAX, g_pnlq_logt; static size_t g_pnlq_peak;\nstatic size_t pnl_q_cap(void) { static long v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MB"); v = e && atol(e) > 0 ? atol(e) : 1024; } return (size_t)v << 20; }\nstatic uint64_t pnl_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC_COARSE, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }\nstatic void pnl_quarantine(void *p, size_t z) {\n    uint64_t ms = pnl_q_ms();\n    if (!ms) { plat_zone_free(g_zone, p); return; }\n    void *out[64]; int no = 0; uint64_t now = pnl_now_ms(), lim[2] = {ms, pnl_q_bigms()};\n    pthread_mutex_lock(&g_pnlq_mu);\n    if (!g_pnlq_init) {\n        g_pnlqq[0].e = calloc(PNL_QCAP, sizeof(pnl_q_ent)); g_pnlqq[1].e = calloc(PNL_QCAP, sizeof(pnl_q_ent)); g_pnlq_init = 1;\n        LOG("PNL: Unreal heap: freed blocks keep their bytes for %llu ms (blocks of %zu KiB and more %llu ms) before glibc reuses them (PNL_UE_QUARANTINE_MS, _BIG_KB, _BIG_MS)",\n            (unsigned long long)ms, pnl_q_bigsz() >> 10, (unsigned long long)lim[1]);\n    }\n    int k = z >= pnl_q_bigsz(); pnl_qq *q = &g_pnlqq[k];\n    if (!q->e || !lim[k]) { pthread_mutex_unlock(&g_pnlq_mu); plat_zone_free(g_zone, p); return; }\n    if (q->t - q->h == PNL_QCAP) { pnl_q_ent *e = &q->e[q->h & (PNL_QCAP - 1)]; g_pnlq_forced++; g_pnlq_forced_n++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; out[no++] = e->p; g_pnlq_bytes -= e->z; q->h++; }\n    q->e[q->t & (PNL_QCAP - 1)] = (pnl_q_ent){p, z, now}; q->t++; g_pnlq_bytes += z; if (g_pnlq_bytes > g_pnlq_peak) g_pnlq_peak = g_pnlq_bytes;\n    for (;;) {   // let go: what is due in either queue; over the cap, the oldest of the two heads (big blocks first when both are as old)\n        if (no == 64) break;\n        pnl_q_ent *h0 = g_pnlqq[0].e && g_pnlqq[0].h != g_pnlqq[0].t ? &g_pnlqq[0].e[g_pnlqq[0].h & (PNL_QCAP - 1)] : NULL;\n        pnl_q_ent *h1 = g_pnlqq[1].e && g_pnlqq[1].h != g_pnlqq[1].t ? &g_pnlqq[1].e[g_pnlqq[1].h & (PNL_QCAP - 1)] : NULL;\n        int j = -1;\n        if (h1 && now - h1->t >= lim[1]) j = 1; else if (h0 && now - h0->t >= lim[0]) j = 0;\n        else if (g_pnlq_bytes > pnl_q_cap() && (h0 || h1)) { j = !h0 ? 1 : !h1 ? 0 : (h1->t <= h0->t ? 1 : 0); pnl_q_ent *e = j ? h1 : h0; g_pnlq_forced++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; }\n        if (j < 0) break;\n        pnl_q_ent *e = j ? h1 : h0; out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlqq[j].h++;\n    }\n    if (now - g_pnlq_logt >= 60000) {\n        if (g_pnlq_logt) LOG("PNL: Unreal heap quarantine: %.0f MiB held (cap %zu MiB, PNL_UE_QUARANTINE_MB), %llu blocks let go early by the cap in the last minute (%llu of them by the count, the youngest %llu ms old), at most %.0f MiB held",\n                             g_pnlq_bytes / 1048576.0, pnl_q_cap() >> 20, (unsigned long long)g_pnlq_forced, (unsigned long long)g_pnlq_forced_n, (unsigned long long)(g_pnlq_forced ? g_pnlq_minage : 0), g_pnlq_peak / 1048576.0);\n        g_pnlq_logt = now; g_pnlq_forced = g_pnlq_forced_n = 0; g_pnlq_minage = UINT64_MAX; g_pnlq_peak = g_pnlq_bytes;\n    }\n    pthread_mutex_unlock(&g_pnlq_mu);\n    for (int i = 0; i < no; i++) plat_zone_free(g_zone, out[i]);\n}\n'),
    # Unreal's own allocator (FMallocBinned3) kept for FINAL FANTASY RESONANCE: upstream cuts its constructor because it reserves 38 GB of address space, which an iPhone
    # cannot give, and runs Unreal's heap on a host malloc zone instead. On that zone the game's render thread kept reading objects whose memory was already someone else's
    # (main+0x164d8fc / +0x164da0c), and vertex data landed on its live shader code. Linux arm64 has the address space, so the engine's own allocator runs as on the Switch
    # (as Eden and ScarletNX run it); the launcher gives such a build a Switch-sized alias region (DM_ALIAS_SIZE), so the engine's 62 GB region is whole. PNL_UE_HOST_MALLOC=1
    # at build time keeps the cut. The rewriter's own bytes change with this edit, so its kept rewrites (rewrite_reuse.py) are made again
    ('dm/tools/patch_nso.py',
     "UE_CALLS, UE_VT, UE_SLOT, ue_why = ue_malloc.find(bytes(IMG), TEXT_END, RO_OFF, DATA_OFF)   # PEANUTS: every constructor call (#290)\n",
     "UE_CALLS, UE_VT, UE_SLOT, ue_why = ue_malloc.find(bytes(IMG), TEXT_END, RO_OFF, DATA_OFF)   # PEANUTS: every constructor call (#290)\n"
     "PNL_UE_OWN_MALLOC = ('0100606026F12000',)   # PNL (scripts/patch_upstream.py): games whose FMallocBinned3 runs (Linux: a Switch-sized alias region, DM_ALIAS_SIZE)\n"
     "if UE_CALLS and os.path.basename(os.environ.get('DM_GAME', '').rstrip('/')).upper() in PNL_UE_OWN_MALLOC and os.environ.get('PNL_UE_HOST_MALLOC') != '1':\n"
     "    print(f'{NAME}: {ue_why}: kept (PNL: Unreal\\'s own allocator runs, in a Switch-sized alias region)'); UE_CALLS = None\n"),
    # On an abort with no message (Unreal's shipping check()): the code around each frame of main and the bytes its adrp + add point at, in the log (FINAL FANTASY RESONANCE)
    ('dm/host/hle_sdk16.c',
     '// Abort: report the call site (module + offset) and the guest backtrace, then exit\nstatic void diag_abort(uint32_t res, void *lr) {\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): an abort without a message (a shipping Unreal check()) is told by its code only. The code around each frame of main on the way to it\n// (frame pointers, up to 10 frames: 0x300 bytes before the return address, 0x40 after) and the bytes of every adrp + add target in that code that lies in main (64 of them),\n// so the check and the data it read can be read from the log. FINAL FANTASY RESONANCE: its render thread aborts at main+0x164da0c with Unreal\'s own allocator\nint dm_guest_as_contains(uintptr_t a);   // hle_svc.c\nstatic void pnl_abort_code(void *fp0) {\n    module_t *mm = NULL; for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) { mm = &g_mod[i]; break; }\n    if (!mm) return;\n    uint64_t base = (uint64_t)(uintptr_t)mm->base, end = base + mm->size;\n    uint64_t *fp = (uint64_t *)fp0;\n    for (int f = 0, shown = 0; fp && f < 64 && shown < 10; f++) {\n        if (((uintptr_t)fp & 7) || !dm_guest_as_contains((uintptr_t)fp) ) break;\n        uint64_t lr = fp[1], nfp = fp[0];\n        if (lr >= base + 0x400 && lr < end) {\n            shown++;\n            uint64_t lo = (lr - 0x300) & ~3ull, hi = lr + 0x40;\n            LOG("PNL: abort frame %d: main+%#llx, code main+%#llx..+%#llx:", shown, (unsigned long long)(lr - base), (unsigned long long)(lo - base), (unsigned long long)(hi - base));\n            for (uint64_t a = lo; a < hi; a += 64) {\n                char ln[16 * 9 + 32]; int k = snprintf(ln, sizeof ln, "  +%#llx:", (unsigned long long)(a - base));\n                for (uint64_t b = a; b < a + 64 && b < hi; b += 4) k += snprintf(ln + k, sizeof ln - k, " %08x", *(uint32_t *)(uintptr_t)b);\n                LOG("%s", ln);\n            }\n            int nt = 0;\n            for (uint64_t a = lo; a + 4 < hi && nt < 64; a += 4) {\n                uint32_t w = *(uint32_t *)(uintptr_t)a;\n                if ((w & 0x9F000000) != 0x90000000) continue;\n                int64_t imm = ((int64_t)(((w >> 5) & 0x7FFFF) << 2 | ((w >> 29) & 3))) << 12; if (imm & (1ll << 32)) imm -= 1ll << 33;\n                uint64_t page = (a & ~0xFFFull) + (uint64_t)imm; unsigned rd = w & 31;\n                for (uint64_t b = a + 4; b < a + 16 && b < hi; b += 4) {\n                    uint32_t v = *(uint32_t *)(uintptr_t)b;\n                    if ((v & 0xFFC00000) != 0x91000000 || ((v >> 5) & 31) != rd) continue;\n                    uint64_t t = page + ((v >> 10) & 0xFFF);\n                    if (t < base || t + 96 > end) break;\n                    char txt[97]; const uint8_t *q = (const uint8_t *)(uintptr_t)t; int m = 0;\n                    for (int i = 0; i < 96; i++) if (q[i]) txt[m++] = q[i] >= 32 && q[i] < 127 ? (char)q[i] : \'.\';\n                    txt[m] = 0; nt++;\n                    LOG("  adrp+add at +%#llx -> main+%#llx: %08x %08x %08x %08x  \\"%s\\"", (unsigned long long)(a - base), (unsigned long long)(t - base),\n                        ((const uint32_t *)q)[0], ((const uint32_t *)q)[1], ((const uint32_t *)q)[2], ((const uint32_t *)q)[3], txt);\n                    break;\n                }\n            }\n        }\n        if (nfp <= (uint64_t)(uintptr_t)fp) break;\n        fp = (uint64_t *)(uintptr_t)nfp;\n    }\n}\n#endif\n' + '// Abort: report the call site (module + offset) and the guest backtrace, then exit\nstatic void diag_abort(uint32_t res, void *lr) {\n'),
    ('dm/host/hle_sdk16.c',
     '    dm_backtrace((uint64_t)__builtin_frame_address(1));\n    die("game aborted");\n',
     '    dm_backtrace((uint64_t)__builtin_frame_address(1));\n#ifdef PEANUTS_LINUX\n    pnl_abort_code(__builtin_frame_address(1));\n#endif\n    die("game aborted");\n'),
    # Diagnostic: copy-backs of GPU-drawn textures into guest memory, logged, and dumped over shader code that changed (they bypass the GPU-write log and page protections)
    ('dm/gfx/vk_android/vka_tex.c',
     'void vka_tex_writeback(VkCommandBuffer cb) {\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): the GPU\'s writes of copied-back textures into guest memory (a linear texture\'s vkCmdCopyImageToBuffer, a block-linear one\'s packing\n// compute pass) are not in the GPU-write log (vka_tex_gw_*), and the CPU\'s page protections do not see them. FINAL FANTASY RESONANCE: shader code in a live pool\n// changed with no CPU write, pool event or logged GPU write over it, next to "texture serial ... 960x540: the CPU wrote it after its copy-back". A ring of the last\n// copy-backs, dumped over the range when shader code changes (hle_nvn.c nvn_prog_rekey)\ntypedef struct { uint64_t serial, lo, hi, frame, fence; const void *pool; uint64_t pgen, live; uint32_t w, h, fmt; int kind; } pnl_wbe;\nenum { PNL_NWB = 4096 };\nstatic pnl_wbe g_pnl_wb[PNL_NWB]; static _Atomic uint64_t g_pnl_nwb;\nstatic void pnl_wb_note(const vka_img *im, uint64_t bytes, int kind) {\n    uint64_t k = atomic_fetch_add(&g_pnl_nwb, 1); pnl_wbe *e = &g_pnl_wb[k % PNL_NWB];\n    e->serial = im->serial; e->lo = (uint64_t)(uintptr_t)im->mem; e->hi = e->lo + bytes; e->frame = vka_frame(); e->fence = vka_fence_last();\n    e->pool = im->pool; e->pgen = im->pgen; e->live = im->pool ? nvn_pool_live(im->pool, NULL, NULL) : 0; e->w = im->w; e->h = im->h; e->fmt = im->d.format; e->kind = kind;\n}\nvoid pnl_wb_dump(uint64_t lo, uint64_t hi) {\n    uint64_t n = atomic_load(&g_pnl_nwb), m = n < PNL_NWB ? n : PNL_NWB; int shown = 0;\n    fprintf(stderr, "[dm]   (%llu copy-backs so far; the replay is at frame %llu)\\n", (unsigned long long)n, (unsigned long long)vka_frame());\n    for (uint64_t i = 0; i < m && shown < 12; i++) {\n        const pnl_wbe *e = &g_pnl_wb[(n - 1 - i) % PNL_NWB];\n        if (e->hi <= lo || e->lo >= hi) continue;\n        shown++;\n        fprintf(stderr, "[dm]   %s copy-back of texture serial %llu %ux%u format %#x into %#llx+%#llx at frame %llu (fence %llu): its pool %p gen %llu, live gen then %llu%s\\n",\n                e->kind ? "block-linear" : "linear", (unsigned long long)e->serial, e->w, e->h, e->fmt, (unsigned long long)e->lo, (unsigned long long)(e->hi - e->lo),\n                (unsigned long long)e->frame, (unsigned long long)e->fence, e->pool, (unsigned long long)e->pgen, (unsigned long long)e->live,\n                e->pgen && e->live != e->pgen ? " (ITS POOL WAS GONE)" : "");\n    }\n    if (!shown) fprintf(stderr, "[dm]   none in the last %llu\\n", (unsigned long long)m);\n}\n#endif\n' + 'void vka_tex_writeback(VkCommandBuffer cb) {\n'),
    ('dm/gfx/vk_android/vka_tex.c',
     '        vk.vkCmdCopyImageToBuffer(cb, im->img, VK_IMAGE_LAYOUT_GENERAL, b, 1, &c);\n',
     '        vk.vkCmdCopyImageToBuffer(cb, im->img, VK_IMAGE_LAYOUT_GENERAL, b, 1, &c);\n#ifdef PEANUTS_LINUX\n        pnl_wb_note(im, (uint64_t)row * (h - 1) + (uint64_t)im->w * bpb, 0);   // PNL (above)\n#endif\n'),
    ('dm/gfx/vk_android/vka_tex.c',
     '            if (tiled_wb_record(cb, im, im->tiled_wb_levels)) any = 0;',
     '#ifdef PEANUTS_LINUX\n            pnl_wb_note(im, im->m.size, 1);   // PNL (above)\n#endif\n            if (tiled_wb_record(cb, im, im->tiled_wb_levels)) any = 0;'),
    ('dm/gfx/nvn/hle_nvn.c',
     'pnl_gw_dump(a, a + n); } }',
     'pnl_gw_dump(a, a + n); { extern void pnl_wb_dump(uint64_t, uint64_t) __attribute__((weak)); if (pnl_wb_dump) { fprintf(stderr, "[dm] PNL: copy-backs of GPU-drawn textures over that shader code, newest first:\\n"); pnl_wb_dump(a, a + n); } } } }'),
    # Diagnostic: which image each present shows (an old frame every other frame: FINAL FANTASY RESONANCE)
    ('dm/gfx/vk_android/vka_present.c',
     '    vka_img *im = it->src ? vka_tex_ref(it->src) : vka_tex_acquire(it->t.serial);\n',
     '    vka_img *im = it->src ? vka_tex_ref(it->src) : vka_tex_acquire(it->t.serial);\n' + '#ifdef PEANUTS_LINUX\n    // PNL (scripts/patch_upstream.py): which image each present shows. FINAL FANTASY RESONANCE on the Thor flips between the current frame and an old one every other\n    // frame: one of its two window textures stops being drawn, or its serial names a different image than the one drawn. Per serial: the image it named at its last\n    // present and that image\'s last use (its fence); a change of image, or no use since its last present, is logged (64 lines each), and counts every 300 presents\n    { static struct { uint64_t serial, fence; const void *im; } ps[8]; static uint64_t np, nstale, nswap; static int nl1, nl2;\n      np++;\n      if (im) { int k = -1; for (int i = 0; i < 8; i++) if (ps[i].serial == it->t.serial) { k = i; break; }\n        if (k < 0) { static int rr; k = rr++ % 8; ps[k].serial = it->t.serial; ps[k].im = NULL; ps[k].fence = 0; }\n        if (ps[k].im && ps[k].im != (const void *)im) { nswap++; if (nl1++ < 64) VLOG("PNL present: ticket %llu window texture serial %llu now names image %p (was %p): fence of its last use %llu",\n            (unsigned long long)it->ticket, (unsigned long long)it->t.serial, (const void *)im, ps[k].im, (unsigned long long)im->last_fence); }\n        else if (ps[k].im && im->last_fence <= ps[k].fence) { nstale++; if (nl2++ < 64) VLOG("PNL present: ticket %llu window texture serial %llu (image %p) shown again with no use since its last present (fence %llu): an old frame",\n            (unsigned long long)it->ticket, (unsigned long long)it->t.serial, (const void *)im, (unsigned long long)im->last_fence); }\n        ps[k].im = im; ps[k].fence = im->last_fence; }\n      if (np % 300 == 0) VLOG("PNL present: %llu presents, %llu showed an image with no use since its last present, %llu a serial naming another image", (unsigned long long)np, (unsigned long long)nstale, (unsigned long long)nswap); }\n#endif\n'),
    # A debug capture asked from the in-game menu (Save a debug capture), replayed by the launcher (peanuts-run PNL_REPLAY)
    ('dm/gfx/vk_android/vka_capture.c',
     'static uint64_t cap_hash_block(const uint8_t *p, size_t n) {\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): a capture asked while the game runs (the in-game menu\'s Save a debug capture, peanuts-run pnl_menu.c): the next frame, into path, as\n// DM_NVN_CAPTURE=@<seconds> chooses it. One at a time; a later ask starts another (its own file)\n__attribute__((visibility("default"))) int pnl_capture_request(const char *path) {\n    if (!path || !*path) return 0;\n    (void)nvn_cap_enabled();   // DM_NVN_CAPTURE read once (g_cap_frame no longer -1)\n    if (g_cap_active) { CRED("a capture is being written: the ask for %s is left out", path); return 0; }\n    strlcpy(g_cap_path, path, sizeof g_cap_path); g_cap_done = 0; g_cap_failed = 0; g_cap_presents = 0; g_cap_at_s = 1e-6; g_cap_frame = 0;\n    CLOG("asked from the in-game menu: the next frame into %s", path);\n    return 1;\n}\n#endif\n' + 'static uint64_t cap_hash_block(const uint8_t *p, size_t n) {\n'),
    # Out-of-bounds image access as on the Switch (PNL_ROBUST_IMG=1, the launcher's default for FINAL FANTASY RESONANCE). A Maxwell surface load past an image's edge reads
    # 0 and a store past it is dropped; the replay turned robust image access off, so on Turnip a compute shader's threads past a size that is not a multiple of its group
    # (Unreal's passes at dynamic resolution: 218, 45, 5 texels...) read what lay there and wrote into whatever memory followed the image: NaN at image edges
    # (DM_VK_NANSCAN: the bottom row of a 384x218 target, the strip past the view of a 640x360 one), damage with no writer the logs could name (floor, models,
    # shader code), black frames. robustImageAccess2 (else robustImageAccess) when the device has it
    ('dm/gfx/vk_android/vka_dev.c',
     '    frob.robustBufferAccess2 = VK_FALSE; frob.robustImageAccess2 = VK_FALSE;   // only nullDescriptor: unbound slots read a null descriptor\n',
     '    frob.robustBufferAccess2 = VK_FALSE; frob.robustImageAccess2 = VK_FALSE;   // only nullDescriptor: unbound slots read a null descriptor\n'
     '#ifdef PEANUTS_LINUX\n'
     '    {   // PNL (scripts/patch_upstream.py): out-of-bounds image access as on the Switch: loads past an image read 0, stores past it are dropped\n'
     '        const char *ri = getenv("PNL_ROBUST_IMG");\n'
     '        if (ri && atoi(ri) > 0) {\n'
     '            VkPhysicalDeviceRobustness2FeaturesKHR qr = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_KHR};\n'
     '            VkPhysicalDeviceVulkan13Features q13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = x_rob ? (void *)&qr : NULL};\n'
     '            VkPhysicalDeviceFeatures2 q2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &q13};\n'
     '            vk.vkGetPhysicalDeviceFeatures2(V.pd, &q2);\n'
     '            if (x_rob && qr.robustImageAccess2) frob.robustImageAccess2 = VK_TRUE;\n'
     '            if (q13.robustImageAccess) f13.robustImageAccess = VK_TRUE;\n'
     '            VLOG("PNL: robust image access %s: an image load past the edge reads 0 and a store past it is dropped, as on the Switch (PNL_ROBUST_IMG=0: off)",\n'
     '                 frob.robustImageAccess2 ? "on (robustImageAccess2)" : f13.robustImageAccess ? "on (robustImageAccess)" : "not on this device");\n'
     '        }\n'
     '    }\n'
     '    {   // PNL: out-of-bounds buffer access as on the Switch (PNL_ROBUST_BUF=1): a vertex fetch past a stream\'s bound size reads 0, as Maxwell\'s vertex fetch\n'
     '        // does; without it Turnip read whatever followed the buffer (FINAL FANTASY RESONANCE: text and models thrown across the screen)\n'
     '        const char *rb = getenv("PNL_ROBUST_BUF");\n'
     '        if (rb && atoi(rb) > 0) {\n'
     '            VkPhysicalDeviceRobustness2FeaturesKHR qr = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_KHR};\n'
     '            VkPhysicalDeviceFeatures2 q2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = x_rob ? (void *)&qr : NULL};\n'
     '            vk.vkGetPhysicalDeviceFeatures2(V.pd, &q2);\n'
     '            if (q2.features.robustBufferAccess) f2.features.robustBufferAccess = VK_TRUE;\n'
     '            if (x_rob && qr.robustBufferAccess2 && f2.features.robustBufferAccess) frob.robustBufferAccess2 = VK_TRUE;\n'
     '            VLOG("PNL: robust buffer access %s: a vertex fetch past a stream\'s size reads 0, as on the Switch (PNL_ROBUST_BUF=0: off)",\n'
     '                 frob.robustBufferAccess2 ? "on (robustBufferAccess2)" : f2.features.robustBufferAccess ? "on (robustBufferAccess)" : "not on this device");\n'
     '        }\n'
     '    }\n'
     '#endif\n'),
    # PNL_SERIAL_THREADS: named guest threads take turns (FINAL FANTASY RESONANCE: its game and render threads raced over freed objects)
    ('dm/host/hle_thread.c', 'static void core_lock_take(thr_t *t) {\n    if (!core_lock_on() || t->clk >= 0 || t->host_owned) return;', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): PNL_SERIAL_THREADS=<name prefix>[,...] (read at start): the guest threads whose names begin so take turns on one lock (slot 3, which no\n// Switch game thread uses), whatever their core masks: two of them never run guest code at the same moment. FINAL FANTASY RESONANCE\'s render thread read objects its game\n// thread had already freed (a TArray with Num 36 > Max 25, then a free of an unrecognized pointer from the same function, main+0x164da0c). A holder that keeps guest code\n// past PNL_SERIAL_SLICE_US (default 2000) while another waits is preempted, as one core\'s threads are\nstatic __thread int tl_serial = -1;\nstatic int pnl_serial(thr_t *t) {\n    if (tl_serial >= 0) return tl_serial;\n    static const char *list; static int inited; if (!inited) { list = getenv("PNL_SERIAL_THREADS"); inited = 1; }\n    if (!list || !*list) return tl_serial = 0;\n    char nb[48]; const char *nm = thr_name(t, nb, sizeof nb); if (!nm || !strcmp(nm, "?")) return 0;   // no name yet: ask again later\n    int hit = 0; const char *q = list;\n    while (*q && !hit) { const char *e = strchr(q, \',\'); size_t n = e ? (size_t)(e - q) : strlen(q); if (n && !strncmp(nm, q, n)) hit = 1; q = e ? e + 1 : q + n; }\n    if (hit) LOG("PNL: thread %#x \'%s\' takes turns with the other PNL_SERIAL_THREADS threads", t->handle, nm);\n    return tl_serial = hit;\n}\nstatic void pnl_serial_take(thr_t *t) {\n    static uint64_t slice = 0; if (!slice) { const char *e = getenv("PNL_SERIAL_SLICE_US"); long v = e ? atol(e) : 2000; slice = (uint64_t)(v > 0 ? v : 2000) * 1000; }\n    const int c = 3;\n    pthread_once(&g_preempt_once, preempt_install);\n    pthread_mutex_lock(&g_core_lk[c].m); uint64_t my = g_core_lk[c].next++; uint64_t w0 = now_ns();\n    while (g_core_lk[c].serving != my) {\n        thr_t *o = g_core_lk[c].owner;\n        if (o && o != t && now_ns() - w0 > slice) { atomic_store(&o->preempt_req, 1); pthread_kill(o->pt, SIGURG); w0 = now_ns(); }\n        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += 500000; if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }\n        pthread_cond_timedwait(&g_core_lk[c].c, &g_core_lk[c].m, &ts);\n    }\n    g_core_lk[c].owner = t;\n    pthread_mutex_unlock(&g_core_lk[c].m); t->clk = c;\n}\n#endif\nstatic void core_lock_take(thr_t *t) {\n#ifdef PEANUTS_LINUX\n    if (t->clk < 0 && !t->host_owned && pnl_serial(t)) { pnl_serial_take(t); return; }\n#endif\n    if (!core_lock_on() || t->clk >= 0 || t->host_owned) return;'),
    # PNL_TBUF_GW_ALL: GPU copies / fills / inline updates count as pending writes for texel buffers (FINAL FANTASY RESONANCE: stale buffer-texture snapshots)
    ('dm/gfx/vk_android/vka_tex.c', 'static _Atomic int g_gw_tb;', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): PNL_TBUF_GW_ALL=1: the GPU\'s copies, fills and inline updates into memory count as pending writes for a read-only texel buffer\n// over them, as a storage texel buffer\'s stores do: such a buffer is read where it is (or through a copy the GPU makes) instead of through the CPU\'s bytes taken\n// before the write ran. FINAL FANTASY RESONANCE (Unreal 5.6) copies its per-frame data into buffers its vertex shaders read as buffer textures: models and text thrown\n// across the screen, flicker\nstatic int pnl_gw_all(void) { static int v = -1; if (v < 0) { const char *e = getenv("PNL_TBUF_GW_ALL"); v = e && atoi(e) > 0; } return v; }\n#define PNL_GWTB(k, v) (((k) == GW_OPAQUE && (v)) || (pnl_gw_all() && ((k) == GW_COPY || (k) == GW_FILL || (k) == GW_UPDATE)))\n#else\n#define PNL_GWTB(k, v) ((k) == GW_OPAQUE && (v))\n#endif\nstatic _Atomic int g_gw_tb;'),
    ('dm/gfx/vk_android/vka_tex.c', '    if (kind == GW_OPAQUE && value) { gwf_add(&g_gwtbf, dst, dst + n);', '    if (PNL_GWTB(kind, value)) { gwf_add(&g_gwtbf, dst, dst + n);'),
    ('dm/gfx/vk_android/vka_tex.c', 'g_gw[i].fence, g_gw[i].kind == GW_OPAQUE && g_gw[i].value, addr, addr + n, done);', 'g_gw[i].fence, PNL_GWTB(g_gw[i].kind, g_gw[i].value), addr, addr + n, done);'),
    ('dm/gfx/vk_android/vka_tex.c', '            if (w->kind == GW_OPAQUE && w->value) atomic_fetch_sub_explicit(&g_gw_tb, 1,', '            if (PNL_GWTB(w->kind, w->value)) atomic_fetch_sub_explicit(&g_gw_tb, 1,'),
    ('dm/gfx/vk_android/vka_tex.c', '            if (g_gw[i].kind == GW_OPAQUE && g_gw[i].value) gwf_add(&g_gwtbf, g_gw[i].lo, g_gw[i].hi);', '            if (PNL_GWTB(g_gw[i].kind, g_gw[i].value)) gwf_add(&g_gwtbf, g_gw[i].lo, g_gw[i].hi);'),
    # ANativeWindow_setFrameRate is not in libnativewindow on Linux: the dlopen of it simply fails (no edit). The frame rate of the panel is the compositor's.
    # PNL_COMPANION_ANY_BUILD=1 (the launcher's default): a companion package made for another update of the game is loaded on this one. The running build is
    # taken as the newest build the package's module lists (the last of module.build_ids), for the module's check, its host API and the per-build data file; a package
    # with no module and no data file for this build takes its last <build>.json. The game's own code patches (load plans) still follow the real build
    ("dm/peanuts/rt/mods/mod_manifest.cpp",
     '            manifest.running_build_id = Common::HexToString(build_id, true);\n',
     '            manifest.running_build_id = Common::HexToString(build_id, true);\n'
     '            std::string pnl_short = build_id_short;   // PNL (scripts/patch_upstream.py): PNL_COMPANION_ANY_BUILD\n'
     '            std::string last; bool listed = false;\n'
     '            if (manifest_json->contains("module") && (*manifest_json)["module"].is_object() && (*manifest_json)["module"].contains("build_ids") &&\n'
     '                (*manifest_json)["module"]["build_ids"].is_array())\n'
     '                for (const auto& j : (*manifest_json)["module"]["build_ids"]) {\n'
     '                    if (!j.is_string()) continue;\n'
     '                    std::string b = j.get<std::string>();\n'
     '                    std::ranges::transform(b, b.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });\n'
     '                    if (b.size() < 16 || b.size() > 64 || !std::all_of(b.begin(), b.end(), [](unsigned char c) { return std::isxdigit(c) != 0; })) continue;\n'
     '                    last = b;\n'
     '                    if (b.compare(0, 16, build_id_short) != 0) continue;\n'
     '                    listed = true;\n'
     '                    // the host knows the build by its first bytes (the rest zeros); a module that compares the whole id (Diablo III\'s: 20 bytes at create) is given\n'
     '                    // the listed id it starts: the same build, its id completed\n'
     '                    std::string host = manifest.running_build_id; while (host.size() > 16 && host.back() == \'0\') host.pop_back();\n'
     '                    if (b.size() > host.size() && b.starts_with(host)) { std::string full = b; while (full.size() < 64) full.push_back(\'0\'); manifest.running_build_id = full; }\n'
     '                }\n'
     '            if (const char* pnl_e = std::getenv("PNL_COMPANION_ANY_BUILD"); pnl_e && pnl_e[0] == \'1\') {\n'
     '                if (!listed && !last.empty()) {\n'
     '                    std::string full = last; while (full.size() < 64) full.push_back(\'0\');\n'
     '                    manifest.running_build_id = full; pnl_short = last.substr(0, 16);\n'
     '                    LOG_WARNING(Core, "DSMod: \'{}\' is made for other builds of the game; loaded as build {} (PNL_COMPANION_ANY_BUILD)", subdir->GetName(), pnl_short);\n'
     '                }\n'
     '                std::string pl = pnl_short;\n'
     '                std::ranges::transform(pl, pl.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });\n'
     '                if (!ds_dir->GetFile(pnl_short + ".json") && !ds_dir->GetFile(pl + ".json") && !ds_dir->GetFile("data.json")) {\n'
     '                    std::string pick;\n'
     '                    for (const auto& f : ds_dir->GetFiles()) {\n'
     '                        const std::string n = f->GetName();\n'
     '                        if (n.size() == 21 && n.ends_with(".json") && std::all_of(n.begin(), n.begin() + 16, [](unsigned char c) { return std::isxdigit(c) != 0; }) && n > pick) pick = n;\n'
     '                    }\n'
     '                    if (!pick.empty()) {\n'
     '                        pnl_short = pick.substr(0, 16);\n'
     '                        std::ranges::transform(pnl_short, pnl_short.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });\n'
     '                        LOG_WARNING(Core, "DSMod: \'{}\' has no data file for this build: {} used (PNL_COMPANION_ANY_BUILD)", subdir->GetName(), pick);\n'
     '                    }\n'
     '                }\n'
     '            }\n'),
    # The module arena below 512 GiB (the Switch's 39-bit space), as Android's kernel places it: on Linux mmap(NULL) gave 0xffff..., and companion modules check the
    # game's pointers against the Switch's space (Diablo III's PlausibleHeap < 1 << 40: a static of main never passed, the bottom screen stayed at "Waiting for the
    # game world"; Animal Crossing's, Octopath's, Xenoblade's, Pokemon's < 1 << 39). Just under the top, away from the guest block (0x4000000000 up); the kernel's
    # choice when no place there is free
    ("dm/host/loader.c",
     '        a = mmap(NULL, total + ARENA_TAIL, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '        a = MAP_FAILED;\n'
     '        { size_t len = (total + ARENA_TAIL + 0xfffffull) & ~0xfffffull;\n'
     '          for (uint64_t top = 0x7f00000000ull; a == MAP_FAILED && top >= 0x7000000000ull + len; top -= 0x200000000ull) {\n'
     '              void *h = (void *)(uintptr_t)((top - len) & ~0x1fffffull);\n'
     '              void *r = mmap(h, total + ARENA_TAIL, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | 0x100000 /* MAP_FIXED_NOREPLACE */, -1, 0);\n'
     '              if (r == h) a = r; else if (r != MAP_FAILED) munmap(r, total + ARENA_TAIL);\n'
     '          } }\n'
     '        if (a == MAP_FAILED) { a = mmap(NULL, total + ARENA_TAIL, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0); LOG("[RED] module arena: no room below 512 GiB; the kernel gave %p", a); }\n'
     '#else\n'
     '        a = mmap(NULL, total + ARENA_TAIL, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);\n'
     '#endif\n'),
    # The package's load plan for this build, by the build id the package lists when it begins with the host's (the host knows the first 16 bytes; Diablo III's plan
    # is under its whole 20-byte id). Never another build's id (PNL_COMPANION_ANY_BUILD): a load plan writes into the game's code
    ("dm/peanuts/rt/peanuts_rt.cpp",
     '        const auto helper = PeanutsHelper::Install(sys, *config, build_id);\n',
     '        auto pnl_bid = build_id;   // PNL (scripts/patch_upstream.py)\n'
     '        { std::string host = Common::HexToString(build_id, true); while (host.size() > 16 && host.back() == \'0\') host.pop_back();\n'
     '          if (manifest->running_build_id.size() > host.size() && manifest->running_build_id.starts_with(host)) pnl_bid = ParseBuildId(manifest->running_build_id.c_str()); }\n'
     '        const auto helper = PeanutsHelper::Install(sys, *config, pnl_bid);\n'),
    ("dm/peanuts/rt/mods/mod_manifest.cpp",
     '            std::string build_id_lower = build_id_short;\n',
     '            std::string build_id_lower = pnl_short;   // PNL: PNL_COMPANION_ANY_BUILD\n'),
    ("dm/peanuts/rt/mods/mod_manifest.cpp",
     '                 {build_id_short + ".json", build_id_lower + ".json", std::string{"data.json"}}) {\n',
     '                 {pnl_short + ".json", build_id_lower + ".json", std::string{"data.json"}}) {   // PNL: PNL_COMPANION_ANY_BUILD\n'),
    ("dm/host/crash.c",
     'static int pnl_skip_fault(siginfo_t *si, ucontext_t *uc) {\n',
     'static int pnl_skip_fault(siginfo_t *si, ucontext_t *uc) {\n'
     '    {   // PNL: Diablo III (build 2607a74f5df7754c): the animation code at main+0x11a740 (a leaf) moves a point by one bone of the skeleton at x3 (64 bytes a bone), the bone\n'
     '        // index read from the caller\'s list at x2 (ldrsw x11, [x2], #0x18; add x11, x3, x11, lsl #6). Now and then that index is garbage (0x2c34d227 once, after minutes\n'
     '        // of play) and the read of the bone at main+0x11a760 lands outside every mapping. Bone 0 is used for that point instead: one point drawn out of place for a frame\n'
     '        static module_t *d3m; static int d3;   // 1 the build matches, -1 not\n'
     '        if (!d3) { d3 = -1; for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) { if (!strncmp(g_mod[i].build_id, "2607a74f5df7754c", 16) || !strncmp(g_mod[i].build_id, "2607A74F5DF7754C", 16)) { d3m = &g_mod[i]; d3 = 1; } break; } }\n'
     '        if (d3 == 1 && PLAT_UC_PC(uc) == (uint64_t)(uintptr_t)d3m->base + 0x11a760 && PLAT_UC_X(uc, 11) != PLAT_UC_X(uc, 3) && (uint64_t)(uintptr_t)si->si_addr == PLAT_UC_X(uc, 11)) {\n'
     '            PLAT_UC_X(uc, 11) = PLAT_UC_X(uc, 3);\n'
     '            static _Atomic unsigned n3; if (atomic_fetch_add(&n3, 1) == 0) { static const char m[] = "[dm] PNL: Diablo III: a bad bone index at main+0x11a760: bone 0 used (the first of these; not a crash)\\n"; ssize_t r = write(2, m, sizeof m - 1); (void)r; }\n'
     '            return 1;\n'
     '        }\n'
     '    }\n'),
    # Mario Tennis Aces (and any game drawing text the same way): the glyph cache, a 4096x4096 R8 texture the CPU rasterizes letters into, sits in a CPU_UNCACHED pool.
    # storage_mode took it as ST_FILL (uploaded once at its first use, never again), so letters added later never reached the screen: missing letters, old ones showing
    ("dm/gfx/vk_android/vka_tex.c",
     '    else if (!(d->flags & NVN_TEXTURE_FLAGS_COMPRESSIBLE) && t->pool && ((pf & (NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS | NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED)) || nvn_flushed(t->mem, t->L.size))\n',
     '#ifdef PEANUTS_LINUX\n'
     '    // PNL (scripts/patch_upstream.py): a texture the follow rule would take at its first use (follow_first: a pool the CPU writes, no GPU-written image over it) but that\n'
     '    // the branch below fills once because its pool is CPU_UNCACHED or was flushed: when it has the shape of a CPU-drawn texture (uncompressed, one level, one layer, 2D),\n'
     '    // it follows its storage instead. Mario Tennis Aces rasterizes letters into its 4096x4096 R8 glyph cache (nn::font) after that first use: uploaded once, its text\n'
     '    // lost every letter added later and showed the old ones. A GPU write over it later still ends the following (tf_skip_locked). PNL_TEX_FOLLOW_FILL=0: as before\n'
     '    else if (follow_first && !comp && d->levels <= 1 && d->depth <= 1 && (d->target == NVN_TEXTURE_TARGET_2D || d->target == NVN_TEXTURE_TARGET_RECTANGLE) && t->pool &&\n'
     '             !(d->flags & NVN_TEXTURE_FLAGS_COMPRESSIBLE) && !(pf & NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS) && ((pf & NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED) || nvn_flushed(t->mem, t->L.size)) &&\n'
     '             VKA_ENV("PNL_TEX_FOLLOW_FILL", 1) != 0 && mem_any_mapped(c, t)) {\n'
     '        want = ST_TRACK; by_df = 1;\n'
     '        static _Atomic int npf; if (atomic_fetch_add(&npf, 1) < 4) VLOG("texture serial %llu %ux%u format %#x pool flags %#x: CPU-written storage, follows it (not filled once; PNL_TEX_FOLLOW_FILL)", (unsigned long long)t->serial, d->width, d->height, d->format, pf);\n'
     '    }\n'
     '#endif\n'
     '    else if (!(d->flags & NVN_TEXTURE_FLAGS_COMPRESSIBLE) && t->pool && ((pf & (NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS | NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED)) || nvn_flushed(t->mem, t->L.size))\n'),
]


# FINAL FANTASY RESONANCE (0100606026F12000) 1.0.1, main 84e182f72ee1da4f477804bd05b54c15, with Unreal's own allocator (patch_nso.py PNL_UE_OWN_MALLOC): the render thread
# (main+0x164da08) sometimes frees a pointer FMallocBinned3 does not know, and Free's check (MallocBinned3.cpp, "Attempt to free an unrecognized pointer") ends the game
# (FATAL from main+0xb0a34, two minutes into play). The fatal block at main+0xb0a1c is entered only by a branch; it now goes to Free's own epilogue (main+0xb0878, the one
# the block before it branches to): the block is not freed (leaked) and the game goes on
FFR_MAIN = '84e182f72ee1da4f477804bd05b54c15'
def ffr_patches(root):
    p = root / 'dm/games/0100606026F12000/patches.py'
    if p.exists():
        if FFR_MAIN in p.read_text(encoding='utf-8'): return
        sys.exit(f'[RED] {p} exists upstream now: the free-of-an-unknown-pointer cut is not added')
    p.write_text("# FINAL FANTASY RESONANCE (0100606026F12000): the rewriter's patches of this game's own builds (written by peanuts-native-linux scripts/patch_upstream.py ffr_patches)\n"
                 "CUTS = {\n"
                 f"  '{FFR_MAIN}': [\n"
                 "    (0xb0a1c, 'c0170390', '97ffff17', \"FMallocBinned3::Free of an unrecognized pointer: adrp x0 (the fatal error's file) → b main+0xb0878 (Free's epilogue): the block is leaked, not fatal\"),\n"
                 "  ],\n}\n", encoding='utf-8')
    print(f'wrote {p.relative_to(root)}')

# The shader translator: Maxwell's .FMZ on FMUL / FFMA (FP32). With it a product with a zero factor is zero whatever the other factor (Inf or NaN times 0 is 0, Direct3D 9's
# rule); the vendored translator read the bits (op.Fmz) and dropped them, so on the Vulkan replay 0 * Inf made NaN where the Switch makes 0 (upstream handles the Switch 2's
# .FMZ, AFmz in InstEmitAmpereAlu.cs, not the Switch's). FINAL FANTASY RESONANCE's depth-of-field and bloom passes wrote NaN outside the view (DM_VK_NANSCAN), and the picture
# flashed black, with black squares on the floor. ci/build.sh builds the translator again from this source and updates the lock and the chain headers
RYU_FA = 'dm/third_party/ryujinx/src/Ryujinx.Graphics.Shader/Instructions/InstEmitFloatArithmetic.cs'
def ryu_fmz(root):
    p = root / RYU_FA
    s = p.read_text(encoding='utf-8')
    if 'PNL: Maxwell .FMZ' in s: return
    reps = [
        ('EmitFfma(context, Instruction.FP32, srcA, srcB, srcC, op.Dest, op.NegA, op.NegC, op.Sat, op.WriteCC);',
         'EmitFfma(context, Instruction.FP32, srcA, srcB, srcC, op.Dest, op.NegA, op.NegC, op.Sat, op.WriteCC, ((int)op.Fmz & 2) != 0);', 5),
        ('EmitFmul(context, Instruction.FP32, op.Scale, srcA, srcB, op.Dest, op.NegA, op.Sat, op.WriteCC);',
         'EmitFmul(context, Instruction.FP32, op.Scale, srcA, srcB, op.Dest, op.NegA, op.Sat, op.WriteCC, ((int)op.Fmz & 2) != 0);', 3),
        ('EmitFmul(context, Instruction.FP32, MultiplyScale.NoScale, srcA, srcB, op.Dest, false, op.Sat, op.WriteCC);',
         'EmitFmul(context, Instruction.FP32, MultiplyScale.NoScale, srcA, srcB, op.Dest, false, op.Sat, op.WriteCC, ((int)op.Fmz & 2) != 0);', 1),
        ('            bool saturate,\n            bool writeCC)\n        {\n            bool isFP64 = fpType == Instruction.FP64;\n\n            srcB = context.FPNegate(srcB, negateB, fpType);\n            srcC = context.FPNegate(srcC, negateC, fpType);\n\n            Operand res = context.FPSaturate(context.FPFusedMultiplyAdd(srcA, srcB, srcC, fpType), saturate, fpType);\n',
         '            bool saturate,\n            bool writeCC,\n            bool fmz = false)\n        {\n            bool isFP64 = fpType == Instruction.FP64;\n\n            srcB = context.FPNegate(srcB, negateB, fpType);\n            srcC = context.FPNegate(srcC, negateC, fpType);\n\n            Operand fma = context.FPFusedMultiplyAdd(srcA, srcB, srcC, fpType);\n\n'
         '            if (fmz)   // PNL: Maxwell .FMZ: a zero factor makes the product 0, so the result is the addend (scripts/patch_upstream.py ryu_fmz)\n            {\n'
         '                fma = context.ConditionalSelect(context.BitwiseOr(context.FPCompareEqual(srcA, ConstF(0)), context.FPCompareEqual(srcB, ConstF(0))), srcC, fma);\n            }\n\n'
         '            Operand res = context.FPSaturate(fma, saturate, fpType);\n', 1),
        ('            bool saturate,\n            bool writeCC)\n        {\n            bool isFP64 = fpType == Instruction.FP64;\n\n            srcB = context.FPNegate(srcB, negateB, fpType);\n\n            if (scale != MultiplyScale.NoScale)\n',
         '            bool saturate,\n            bool writeCC,\n            bool fmz = false)\n        {\n            bool isFP64 = fpType == Instruction.FP64;\n\n            srcB = context.FPNegate(srcB, negateB, fpType);\n\n            if (scale != MultiplyScale.NoScale)\n', 1),
        ('            Operand res = context.FPSaturate(context.FPMultiply(srcA, srcB, fpType), saturate, fpType);\n',
         '            Operand mul = context.FPMultiply(srcA, srcB, fpType);\n\n'
         '            if (fmz)   // PNL: Maxwell .FMZ: a zero factor makes the product 0 (scripts/patch_upstream.py ryu_fmz)\n            {\n'
         '                mul = context.ConditionalSelect(context.BitwiseOr(context.FPCompareEqual(srcA, ConstF(0)), context.FPCompareEqual(srcB, ConstF(0))), ConstF(0), mul);\n            }\n\n'
         '            Operand res = context.FPSaturate(mul, saturate, fpType);\n', 1),
    ]
    for old, new, n in reps:
        c = s.count(old)
        if c != n: sys.exit(f'[RED] {RYU_FA}: {c} places for the .FMZ edit, not {n} (upstream changed):\n{old}')
        s = s.replace(old, new)
    p.write_text(s, encoding='utf-8')
    print(f'patched {RYU_FA} (Maxwell .FMZ)')

def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    root = Path(sys.argv[1])
    for rel, old, new in EDITS:
        p = root / rel
        s = p.read_text(encoding='utf-8')
        if new in s:
            continue   # applied already
        n = s.count(old)
        if n != 1:
            sys.exit(f'[RED] {rel}: the text to patch is there {n} times, not once (upstream changed):\n{old}')
        p.write_text(s.replace(old, new), encoding='utf-8')
        print(f'patched {rel}')
    ffr_patches(root)
    ryu_fmz(root)

if __name__ == '__main__':
    main()
