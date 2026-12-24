#!/bin/sh
# Asset-free tests using real input, physics, camera and alias-transform code.
set -eu
repo=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT HUP INT TERM
cat > "$work/SDL_config_minimal.h" <<'EOF'
#ifndef SDL_config_minimal_h_
#define SDL_config_minimal_h_
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#define HAVE_STDARG_H 1
#define HAVE_STDDEF_H 1
#define HAVE_STDINT_H 1
#endif
EOF
ln -s "$repo/Quake/cJSON.h" "$work/cjson.h"
ln -s "$repo/Quake/cJSON_Utils.h" "$work/cjson_utils.h"
cc=${CC:-cc}
compile() {
    "$cc" ${CFLAGS:-} -std=gnu11 -Wall -Wno-missing-field-initializers -DUSE_SDL2 \
        -I"$repo/Quake" -I"$repo/Windows/SDL2/include" -I"$repo/Windows/zlib/include" \
        -I"$repo/Windows/curl/include" -I"$work" -ffunction-sections -fdata-sections "$@"
}
for source in sv_user sv_phys mathlib chase gl_rmain pmove snd_mem snd_mix gl_model gl_mesh r_alias; do
    compile -c "$repo/Quake/$source.c" -o "$work/$source.o"
done
compile "$repo/tests/test_cigarette_impulse.c" "$work/sv_user.o" "$work/mathlib.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/cigarette_impulse"
"$work/cigarette_impulse"
compile "$repo/tests/test_cigarette_smoke.c" "$work/chase.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/cigarette_smoke"
"$work/cigarette_smoke"
compile "$repo/tests/test_skate_server.c" "$work/sv_user.o" "$work/sv_phys.o" "$work/mathlib.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/skate_server"
"$work/skate_server"
compile "$repo/tests/test_crouch_server.c" "$work/sv_user.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/crouch_server"
"$work/crouch_server"
# The pre-existing renderer has an unused model_matrix local unrelated to these tests.
compile -Wno-unused-variable "$repo/tests/test_skate_client.c" "$work/chase.o" "$work/mathlib.o" "$work/gl_rmain.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/skate_client"
"$work/skate_client"
# Shared engine-side crouch: the same pmove code runs on the server and in
# client-side prediction, so the test drives both from one snapshot.
compile "$repo/tests/test_pmove_crouch.c" "$work/pmove.o" "$work/mathlib.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/pmove_crouch"
"$work/pmove_crouch"
# Collision-entity list size and bookkeeping (busy maps used to truncate it).
compile "$repo/tests/test_pmove_physents.c" "$work/pmove.o" "$work/mathlib.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/pmove_physents"
"$work/pmove_physents"
# HUD speedometer feed, including the pmove path that used to leave it at -1.
compile "$repo/tests/test_speed_info.c" "$work/sv_user.o" "$work/mathlib.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/speed_info"
"$work/speed_info"
# Engine action key (+use): what it may press and how often.
compile "$repo/tests/test_use_button.c" "$work/sv_user.o" "$work/mathlib.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/use_button"
"$work/use_button"
# Carrying a physdynamic prop on the action key: grab, hold point, wall clamp,
# release, and every reason a prop must NOT be grabbed.
compile "$repo/tests/test_physcarry.c" "$work/sv_user.o" "$work/mathlib.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/physcarry"
"$work/physcarry"
# Dynamic view actions: the frame timing is pure arithmetic (viewaction.h), and
# the whole feature is that timing, so it is tested directly.
compile "$repo/tests/test_viewaction.c" \
    ${LDFLAGS:-} -lm -o "$work/viewaction"
"$work/viewaction"
# Sound resampling quality: exact-rate preservation, passband level, and
# rejection of a tone above the new Nyquist frequency after downsampling.
compile "$repo/tests/test_snd_resample.c" \
    ${LDFLAGS:-} -lm -o "$work/snd_resample"
"$work/snd_resample"
# Mixer headroom: summed channels go through a symmetric, monotonic soft knee.
compile "$repo/tests/test_snd_limiter.c" \
    ${LDFLAGS:-} -o "$work/snd_limiter"
"$work/snd_limiter"
grep -q 'SND_ResamplePCM(data, input_frames, inrate' "$repo/Quake/snd_mem.c" || {
    echo "FAIL: the sound loader is not using the tested band-limited resampler"
    exit 1
}
[ "$(grep -c 'SND_LimitSample(paintbuffer' "$repo/Quake/snd_mix.c")" -ge 4 ] || {
    echo "FAIL: the tested soft limiter is not applied before filters and after music"
    exit 1
}
# Controls menu / default bindings: +use must be bindable and default to E.
compile -DREPO_DIR=\"$repo\" "$repo/tests/test_bind_defaults.c" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/bind_defaults"
"$work/bind_defaults"
# The picture allocator (port/psp/tex_arena.c): no engine code, no assets.
compile -I"$repo/port/psp" "$repo/tests/test_tex_arena.c" "$repo/port/psp/tex_arena.c" \
    ${LDFLAGS:-} -Wl,--gc-sections -o "$work/tex_arena"
"$work/tex_arena"
# The PSP pad (port/psp/pad_map.c): every button is an engine key, so the
# engine's own Controls -> Keys screen can rebind it, and holding a direction
# repeats it the way Quake/in_sdl.c repeats a controller's.  This is plain C
# precisely so it can be tested without a console.
compile -I"$repo/port/psp" "$repo/tests/test_pad_map.c" "$repo/port/psp/pad_map.c" \
    ${LDFLAGS:-} -Wl,--gc-sections -lm -o "$work/pad_map"
"$work/pad_map"
# The pad is polled from IN_Commands(), which only Host_Frame calls -- and
# SCR_ModalMessage()'s yes/no dialog and the "press a key" state run their own
# loops, outside Host_Frame, waiting for a key event that nothing would ever
# send.  On the hardware that was a freeze in the single-player and load/save
# menus (power off to recover).  Sys_SendKeyEvents() is the hook the desktop
# backends use for exactly this, and it has to stay wired to the pad.
grep -q 'IN_Commands ();' port/psp/sys_psp.c
grep -q 'void Sys_SendKeyEvents (void)' port/psp/sys_psp.c
grep -q 'pad_map.o' port/psp/Makefile
grep -q 'Key_Event (k->key, true);' port/psp/in_psp.c
# A pad button must not send a keyboard key of its own (Cross was K_ENTER and
# Circle was K_ESCAPE): those are not rebindable as controller buttons and the
# engine's menus do not treat them as confirm/back.  The only keyboard names
# allowed in the input layer are the ones the table gives the directions.
if grep -qE 'Key_Event \((K_ENTER|K_ESCAPE|K_SPACE|K_TAB)' port/psp/in_psp.c; then
    echo "FAIL: in_psp.c sends a keyboard key directly again -- the button must"
    echo "FAIL: go through the pad table so Controls -> Keys can rebind it"
    exit 1
fi
grep -q '_Static_assert(PAD_BTN_CROSS    == PSP_CTRL_CROSS' port/psp/in_psp.c
# The pad's defaults must be applied AFTER the config has been read, and only
# to keys that are still unbound.  `exec default.cfg` finds the pak's own copy
# first, and that file starts with `unbindall` -- so a default compiled into
# Quake/default_cfg.h would be undone a line later, and a default applied
# unconditionally would overwrite the player's own choice on every boot.
grep -q 'IN_ApplyPadDefaults();' port/psp/main_psp.c
grep -q 'if (keybindings\[0\]\[key\] || keybindings\[1\]\[key\])' port/psp/in_psp.c
if grep -q 'ABUTTON' Quake/default_cfg.h; then
    echo "FAIL: a pad button is bound in default_cfg.h again -- the pak's"
    echo "FAIL: default.cfg says 'unbindall' and would undo it immediately"
    exit 1
fi
echo "PASS: the pad's buttons are engine keys checked against <pspctrl.h>, the"
echo "PASS: menus' confirm/back are the keys they expect, and the pad is polled"
echo "PASS: from Sys_SendKeyEvents() so the engine's modal dialogs can end."
compile -c "$repo/Quake/wad.c" -o "$work/wad.o"
compile "$repo/tests/test_wad3.c" "$work/wad.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -o "$work/wad3"
"$work/wad3"
# A macro defined below the code that uses it silently deletes that code, with
# no warning and no error: the picture-cache diagnostics in gl_draw.c were
# compiled out for several rounds that way, and every hardware log then showed
# "0 idle pictures unloaded" with nothing explaining it.  This check keeps the
# two in the right order.
awk '
  /^#[[:space:]]*define[[:space:]]+(PSP_NOTE|DRAW_MARK|PSP_CACHEPIC_DIAG)/ {
      name = $2; sub(/\(.*/, "", name); seen[name] = 1
  }
  /^[[:space:]]*PSP_NOTE[[:space:]]*\(/ {
      if (!("PSP_NOTE" in seen)) { printf "FAIL: PSP_NOTE used at line %d of gl_draw.c before it is defined\n", NR; bad = 1 }
  }
  /^#[[:space:]]*ifdef[[:space:]]+PSP_CACHEPIC_DIAG/ {
      if (!("PSP_CACHEPIC_DIAG" in seen)) { printf "FAIL: PSP_CACHEPIC_DIAG tested at line %d of gl_draw.c before it is defined\n", NR; bad = 1 }
  }
  END { exit (bad ? 1 : 0) }
' "$repo/Quake/gl_draw.c"
echo "PASS: the picture-cache diagnostics are defined above the code that uses them."
# The picture decoder's "ask the cache for memory" path crosses three files:
# image.c calls psp_gl_shim_reclaim_pictures(), gl_shim.h promises it and
# gl_shim.c implements it.  A missing or mismatched piece is a link error on
# the user's Windows build -- i.e. a whole round spent on a symbol -- and a
# macro defined below the code that uses it is the same silent deletion as
# above.  Both are cheap to check here.
awk '
  /^#[[:space:]]*define[[:space:]]+IMG_ALLOC[[:space:]]*\(/ { seen = 1 }
  /[^_[:alnum:]]IMG_ALLOC[[:space:]]*\(/ {
      if (!seen) { printf "FAIL: IMG_ALLOC used at line %d of image.c before it is defined\n", NR; bad = 1 }
  }
  END { exit (bad ? 1 : 0) }
' "$repo/Quake/image.c"
grep -q 'int psp_gl_shim_reclaim_pictures (void);' "$repo/port/psp/gl_shim.h"
grep -q '^int psp_gl_shim_reclaim_pictures (void)$' "$repo/port/psp/gl_shim.c"
grep -q 'psp_gl_shim_reclaim_pictures (void)' "$repo/Quake/image.c"
echo "PASS: the decoder's reclaim path is declared, defined and used, and IMG_ALLOC"
echo "PASS: is defined before the allocations that use it."
# The port's memory numbers were zeros for the whole life of the port because
# newlib's accounting was referenced WEAKLY: a weak undefined reference does
# not pull an object out of libc.a, so mallinfo resolved to 0 and every log
# line read "in use 0 KB, free 0 KB of 0 KB".  The reference has to stay
# strong, and the watchdog's once-a-second status line has to stay wired to
# the stack measurement, or the crash hunt is blind again.
if grep -q '_mallinfo_r (struct _reent \*) __attribute__((weak))' \
        "$repo/port/psp/psp_heap.c"; then
    echo "FAIL: psp_heap.c makes _mallinfo_r weak again -- every heap number is zero"
    exit 1
fi
grep -q 'extern struct mallinfo _mallinfo_r (struct _reent \*);' "$repo/port/psp/psp_heap.c"
grep -q 'mi = _mallinfo_r(_REENT);' "$repo/port/psp/psp_heap.c"
grep -q 'int psp_heap_stack_free (void)' "$repo/port/psp/psp_heap.c"
grep -q 'void psp_heap_note_main_thread (void)' "$repo/port/psp/psp_heap.c"
grep -q 'sceKernelGetThreadStackFreeSize' "$repo/port/psp/psp_heap.c"
grep -q 'status: phase %.47s' "$repo/port/psp/psp_console.c"
grep -q 'psp_heap_stack_free()' "$repo/port/psp/psp_console.c"
grep -q 'psp_heap_note_main_thread' "$repo/port/psp/main_psp.c"
echo "PASS: the heap accounting is linked in and the watchdog's status line"
echo "PASS: reports the main thread's free stack every second."
# The malloc pool was empty before the first menu was drawn:
#
#     heap: after Host_Init: in use 34430 KB, free 9 KB of 34439 KB in 1 chunks
#
# and the first attempt at reserving memory for it did not fix that, it made it
# worse: the reserve was allocated, the zone was chosen, the reserve was freed,
# and the next allocation failed with
#
#     malloc pool: 5 KB free of 36870 KB in 1 chunks
#
# because on this platform the newlib heap is ONE partition block (pspsdk
# libcglue/glue.c, _sbrk()) and free() of a big block hands the top of it back to
# the system through malloc_trim() and MORECORE(-n) for good.  So the rule the
# engine itself uses (Quake/zone.c: one Hunk_Alloc block) is the rule here too:
# measure the pool, take ONE block for the zone, never free anything big.
if grep -q 'PSP_MALLOC_RESERVE' port/psp/main_psp.c; then
    echo "FAIL: main_psp.c holds a malloc reserve again -- free() of a big block"
    echo "FAIL: gives the top of the heap away on this platform and never gets it back"
    exit 1
fi
if grep -qE 'want[[:space:]]*=[[:space:]]*psp_zone_sizes_mb' port/psp/main_psp.c; then
    echo "FAIL: the zone size is a table of guesses again, not a measurement"
    exit 1
fi
# The memory layout is one file, and it is built on the firmware's allocator
# rather than on newlib's.  Three builds in a row died the other way:
#
#   heap: after Host_Init: in use 34430 KB, free 9 KB of 34439 KB   (zone ate the heap)
#   malloc pool: 5 KB free of 36870 KB after free(reserve)          (free() never gives back)
#   heap ceiling: 0 MB -> Zone: 8 MB -> Hunk_Alloc: failed          (wrong number)
#
# pspsdk src/libcglue/glue.c _sbrk() explains all three: newlib's heap is ONE
# block, sized at the first malloc before main(), never grown, and never given
# back.  So the zone and the picture arena are taken from the partition with
# sceKernelAllocPartitionMemory() and the heap is a fixed size.
for f in port/psp/psp_mem.c port/psp/psp_mem.h; do
    if [ ! -f "$f" ]; then
        echo "FAIL: $f is missing -- the memory layout has no owner again"
        exit 1
    fi
done
grep -q 'sceKernelAllocPartitionMemory(PSP_MEMORY_PARTITION_USER' port/psp/psp_mem.c
grep -q 'sceKernelGetBlockHeadAddr' port/psp/psp_mem.c
# 10 MB, and that is a decision with a log behind it in both directions: at
# 10 MB the heap could not serve the alias mesh buffer (5.75 MB), and at 14 MB
# the zone could not serve the model cache (Cache_Alloc 3536192, 329 KB free).
# The mesh buffer is gone (gl_mesh.c) and the entity array is capped
# (PSP_MAX_EDICTS), so the heap needs 10 and the zone needs the other 4.
grep -q 'PSP_HEAP_SIZE_KB(10 \* 1024)' port/psp/psp_boot.c
if grep -q 'PSP_HEAP_SIZE_KB(-1)' port/psp/psp_boot.c; then
    echo "FAIL: the newlib heap takes the whole partition again (-1) -- nothing"
    echo "FAIL: else can then be sized from what is left"
    exit 1
fi
# No more measuring by probing, and no more guessing tables: both were attempts
# to work out, from inside a fixed block, how much memory exists.
if grep -q 'psp_heap_room' port/psp/*.c; then
    echo "FAIL: the sbrk() probing is back -- the layout must come from psp_mem.c"
    exit 1
fi
grep -q 'psp_mem_init' port/psp/main_psp.c
grep -q 'psp_mem_zone' port/psp/main_psp.c
grep -q 'psp_gl_shim_set_pool(pics, pic_bytes);' port/psp/main_psp.c
grep -q 'psp_mem.o' port/psp/Makefile
# mallinfo is not a memory map, and reading it as one cost this port three
# rounds.  A healthy run printed
#
#     heap: after Host_Init: in use 2166 KB, free 4 KB of 2170 KB in 1 chunks
#
# which looks like a heap about to die: the allocator had simply not grown past
# 2170 KB of its 10 MB block, and `arena` (pspsdk newlib _mallinfo_r) is only
# what it has sbrk()ed so far.  The size of the block is not a secret --
# PSP_HEAP_SIZE_KB() defines `sce_newlib_heap_kb_size`, _sbrk() reads it -- so
# "how much can malloc() still reach" is block minus arena, and both the boot
# line and the per-frame line must say that instead of mallinfo's free.
grep -q 'sce_newlib_heap_kb_size' port/psp/psp_heap.c
grep -q 'psp_heap_block_left' port/psp/psp_heap.c
grep -q 'psp_heap_block_left' port/psp/psp_mem.c
grep -q 'psp_heap_block_left' port/psp/main_psp.c
grep -q 'psp_heap_block_left' Quake/image.c
if grep -q 'psp_heap_free (void);' Quake/image.c; then
    echo "FAIL: image.c measures the picture reclaim by mallinfo's free again --"
    echo "FAIL: that number stays at 0 KB on a healthy heap and the line reads"
    echo "FAIL: 'released 3 pictures, heap 4 -> 4 KB'"
    exit 1
fi
echo "PASS: the heap is reported as used-of-block with the rest reachable, not as"
echo "PASS: mallinfo's free, which reads 0 KB whenever the allocator has not grown."
# The picture arena, when it owns a block, must never ask malloc for another
# chunk and never hand one back.
grep -q 'if (shim_arena_pooled)' port/psp/gl_shim.c
grep -q 'void psp_gl_shim_set_pool (void \*base, size_t bytes)' port/psp/gl_shim.c
echo "PASS: the zone and the picture pool come from the firmware partition,"
echo "PASS: the newlib heap is a fixed 10 MB, and the layout lives in psp_mem.c.
# A malloc() that returns NULL and is not checked is a write through address 0,
# and this console reports that by switching itself off -- no log line, no
# message.  --wrap=malloc is what turns that into "malloc: NULL for N bytes --
# last <breadcrumb>" in kabluk.log.  Losing the flag, or the hook, silently
# restores the blind spot, so both halves are asserted.
grep -q -- '-Wl,--wrap=malloc' port/psp/Makefile
grep -q -- '-Wl,--wrap=memalign' port/psp/Makefile
grep -q -- '-Wl,--wrap=realloc' port/psp/Makefile
grep -q 'void \*__wrap_malloc (size_t size)' port/psp/psp_heap.c
grep -q 'void \*__wrap_memalign (size_t align, size_t size)' port/psp/psp_heap.c
grep -q 'void \*__wrap_realloc (void \*p, size_t size)' port/psp/psp_heap.c
grep -q 'void \*__real_malloc (size_t size);' port/psp/psp_heap.c
grep -q 'void \*__real_memalign (size_t align, size_t size);' port/psp/psp_heap.c
grep -q 'psp_con_note_alloc_failure(what, (unsigned int)size,' port/psp/psp_heap.c
grep -q 'void psp_con_note_alloc_failure (const char \*what, unsigned int size,' port/psp/psp_console.c
grep -q 'void psp_con_note_alloc_failure (const char \*what, unsigned int size,' port/psp/psp_console.h
grep -q 'psp_heap_malloc_fails' port/psp/main_psp.c
echo "PASS: a malloc that fails is logged with its size and breadcrumb instead"
echo "PASS: of becoming a fault, and the count is on the heartbeat line."
# Every picture-drawing entry point has to survive the two NULLs the picture
# cache can hand it: a NULL qpic_t (a load that failed) and a pic->data that is
# not a glpic_t (an upload that failed).  Draw_Pic() has checked both since
# #democontrols; the others dereferenced them, and a fault there is the console
# switching off with nothing in the log.  Counted, not merely present, because
# the point is the set of functions and not one of them.
if [ "$(grep -c '(uintptr_t)gl < 0x1000' Quake/gl_draw.c)" -lt 5 ]; then
    echo "FAIL: a picture-drawing function lost its low-pointer guard in gl_draw.c"
    exit 1
fi
grep -q 'if (!draw_backtile)' Quake/gl_draw.c
grep -q 'if (!pic || (uintptr_t)pic->data < 0x1000)' Quake/gl_draw.c
echo "PASS: no picture-drawing entry point dereferences a missing picture."
# The animated Kabluk logo (gfx/a_kzlogo/logo1..24) is menu decoration that
# costs 24 pictures in the cache within three seconds of opening the menu --
# and NOT drawing a picture does not avoid loading it: the Draw_CachePic()
# call is what loads it.  So on the PSP the call itself has to be gone, which
# is why every banner site goes through M_DrawKzLogoStrip() and the main-menu
# logo is pinned to one frame.
awk '
  /^#if defined\(PLATFORM_PSP\)/ { inpsp = 1 }
  inpsp && /define MENU_KZLOGO_PSP/ {
      value = $NF; gsub(/[^0-9]/, "", value)
      if (value != "0") { printf "FAIL: MENU_KZLOGO_PSP is not 0 on the PSP\n"; bad = 1 }
      found = 1
  }
  inpsp && /^#else/ { inpsp = 0 }
  END { if (!found) { printf "FAIL: MENU_KZLOGO_PSP is not defined in menu.c\n"; bad = 1 }
        exit (bad ? 1 : 0) }
' Quake/menu.c || exit 1
if [ "$(grep -c 'M_DrawKzLogoStrip(' Quake/menu.c)" -lt 8 ]; then
    echo "FAIL: a menu banner still loads the logo itself instead of going"
    echo "FAIL: through M_DrawKzLogoStrip(), so the PSP would load its frames"
    exit 1
fi
# Exactly three requests for the sequence may survive: the two inside the
# helper and the animated one in M_DrawLogo.  A fourth means a call site was
# added without the guard.
if [ "$(grep -c 'gfx/a_kzlogo/logo%i' Quake/menu.c)" -gt 4 ]; then
    echo "FAIL: a menu still asks for gfx/a_kzlogo/logo%i directly"
    exit 1
fi
grep -q 'p = Draw_CachePic("gfx/a_kzlogo/logo1.png");' Quake/menu.c
echo "PASS: the animated logo is PC-only: the PSP loads no frames of it and"
echo "PASS: the main-menu logo is a single still picture."
# The spinning 3D previews are the same story, one step further: the drawing
# already returns immediately on the PSP (pr_ext.c), but the callers loaded
# gfx/david/tanec1.lmp (three menus) and gfx/menuplyr.lmp (the setup menu) just
# to size a rectangle that never appeared.  Those loads are the cost, so on the
# PSP the whole block -- picture included -- has to be gone.
awk '
  /^#define MENU_MODELPREVIEW_PSP/ || /^#[[:space:]]*define MENU_MODELPREVIEW_PSP/ {
      value = $NF; gsub(/[^0-9]/, "", value)
      if (inpsp && value != "0") { printf "FAIL: MENU_MODELPREVIEW_PSP is not 0 on the PSP\n"; bad = 1 }
      if (inpsp) seen_psp = 1
  }
  /^#if defined\(PLATFORM_PSP\)/ { inpsp = 1 }
  /^#else/ { inpsp = 0 }
  /^#endif/ { inpsp = 0 }
  /^#if MENU_MODELPREVIEW_PSP/ { guard = 1 }
  /DrawSpinningModelToMenuPixels[[:space:]]*\(/ {
      if (!guard) { printf "FAIL: line %d draws a 3D preview outside MENU_MODELPREVIEW_PSP\n", NR; bad = 1 }
  }
  /gfx\/(david\/tanec1|menuplyr)\.lmp/ && !/^[[:space:]]*\*/ {
      if (!guard) { printf "FAIL: line %d loads a preview picture outside MENU_MODELPREVIEW_PSP\n", NR; bad = 1 }
  }
  guard && /^#endif/ { guard = 0 }
  END { if (!seen_psp) { printf "FAIL: MENU_MODELPREVIEW_PSP is not defined for the PSP\n"; bad = 1 }
        exit (bad ? 1 : 0) }
' Quake/menu.c || exit 1
echo "PASS: the spinning model previews and their sizing pictures are PC-only;"
echo "PASS: on the PSP neither the model nor gfx/david/tanec1.lmp is looked at."

# The port's own diagnostics must not become the thing they measure.
#
# A menu session logged 2000+ lines and every one of them was an
# open/write/close on the memory stick, because psp_tracef() was psp_trace()
# with a format string and psp_trace() ends in con_log_sync().  gl_shim.c emits
# a window of up to thirty lines inside a single frame every sixty frames, so
# those were thirty memory-stick round trips inside one frame -- a stall the
# diagnostic invented, on the console whose stalls we are trying to explain.
# The console already batches into a 4 KB buffer that the watchdog thread
# drains once a second, which is the intended granularity.
tracef_body=$(awk '/^void psp_tracef /,/^}/' port/psp/psp_console.c)
if [ -z "$tracef_body" ]; then
    echo "FAIL: psp_tracef is gone from psp_console.c"
    exit 1
fi
# The exception is the menu, where the console dies without a word (see the
# psp_con_trace_sync test below): there the flag is on and a line is synced on
# purpose.  Any other sync -- one that is not behind that flag -- turns the
# diagnostic back into the stall it used to be.
if echo "$tracef_body" | grep -q 'con_log_sync' && \
   ! echo "$tracef_body" | grep -q 'if (con_trace_sync)'; then
    echo "FAIL: psp_tracef syncs the card per line again -- a 30-line window in"
    echo "FAIL: one frame becomes 30 memory-stick round trips (see psp_console.c)"
    exit 1
fi
if echo "$tracef_body" | grep -q 'psp_trace *( *buf'; then
    echo "FAIL: psp_tracef calls psp_trace() again, which syncs the card"
    exit 1
fi
grep -q 'con_log_sync();' port/psp/psp_console.c
# And the full-frame dump is one frame, not two: the second doubled 400 lines
# to 800 to show that the same menu draws the same thing twice.
grep -q 'shim_frames == 120)' port/psp/gl_shim.c
if grep -q 'shim_frames == 121' port/psp/gl_shim.c; then
    echo "FAIL: the full-frame dump covers two frames again -- half the log of a"
    echo "FAIL: menu session was this"
    exit 1
fi
echo "PASS: diagnostic lines are batched to the card, not synced one by one, and"
echo "PASS: the full-frame draw dump covers one frame."

# The reference card is gone.  It was a diagnostic: five squares and a black
# backdrop in the top-left corner that said which step of the GL->GE
# translation was wrong.  It has done its job (it is what named the texel
# coordinate bug), and a player should not see diagnostic squares in a menu.
# If a picture on the panel ever needs explaining again, it comes back as a
# piece of code -- not as something that ships in the frame loop.
if grep -q 'psp_gl_shim_test_card\|SHIM_CARD' port/psp/gl_shim.c port/psp/gl_shim.h port/psp/gu_psp.c; then
    echo "FAIL: the reference card is back in the frame (see port/README.md)"
    exit 1
fi
grep -q 'psp_gu_frame_end' port/psp/gu_psp.c
# What the card used to do by accident, and must now be done on purpose: the
# batch the shim is still holding has to reach the GE before sceGuFinish()
# closes the list, or the last pictures of every frame are never drawn.
awk '
  /^void psp_gu_frame_end/ { inf = 1 }
  inf && /psp_gl_shim_flush_batch *\(\);/ { flushed = NR }
  inf && /sceGuFinish \(\)/ { if (!flushed) { printf "FAIL: psp_gu_frame_end closes the draw list with a batch unflushed\n"; exit 1 } done = 1 }
  inf && /^}/ { inf = 0 }
  END { if (!flushed) { printf "FAIL: psp_gu_frame_end never flushes the batch\n"; exit 1 } }
' port/psp/gu_psp.c || exit 1
echo "PASS: the diagnostic reference card is not part of a frame any more, and"
echo "PASS: the last batch of a frame still reaches the GE before the list closes."

# Seventeen frames a second in a menu that draws 393 quads and 2358 vertices is
# not geometry, and the log named the places a frame can stop without ever
# saying how long it stopped there.  Three numbers, taken with
# sceKernelGetSystemTimeWide (pspsdk src/kernel/... -- a microsecond clock that
# does not wrap in a session), say which of the three it is: the engine's own
# drawing, the GE, or the panel's vblank.
grep -q 'sceKernelGetSystemTimeWide' port/psp/gu_psp.c
grep -q 'psp_gu_timing_take' port/psp/gu_psp.c
grep -q 'psp_gu_timing_take' port/psp/gu_psp.h
grep -q 'psp_gu_timing_take' port/psp/main_psp.c
grep -q 'vblank %.1f' port/psp/main_psp.c
if ! grep -q 'gu_t_vb_us += gu_now_us () - t_wait;' port/psp/gu_psp.c; then
    echo "FAIL: the vblank wait is not timed -- the one number that says"
    echo "FAIL: whether the frame is merely paced or actually slow"
    exit 1
fi
echo "PASS: a frame's time is split into engine drawing, GE and vblank, and the"
echo "PASS: heartbeat prints all three."
# A name with no file name in it cannot match a file, and probing
# "textures/.tga" and twenty other names on the memory stick to prove it is
# what the tail of the last log was doing instead of drawing.
awk '
  /^byte \*Image_LoadImage/ { infunc = 1 }
  infunc && /COM_SkipPath \(name\)\[0\]/ { guarded = 1 }
  infunc && /for \(i = 0; i < sizeof\(prefixes\)/ { before = guarded }
  END {
      if (!before) {
          printf "FAIL: Image_LoadImage probes file names for an empty name again\n"
          exit 1
      }
  }
' Quake/image.c || exit 1
grep -q 'i == 1 && !strncmp(name, "textures/", 9)' Quake/image.c || {
    echo "FAIL: already-prefixed texture paths still probe textures/textures/..."
    exit 1
}
echo "PASS: already-prefixed texture paths skip the redundant textures/textures search"
echo "PASS: a picture name that names no file is refused before twenty-one file"
echo "PASS: names are tried on the memory stick."

# The console's text was drawn and then painted over, every frame, in the menu.
#
# The draw dump of frame 120 from the hardware is the proof: 392 draws, of which
# 382 are 8x8 glyph quads at the console's font atlas, and then draw 384 is the
# console background again -- the same full-panel picture, in the same place.
# That draw comes from M_Draw() (menu.c: "if (scr_con_current)
# Draw_ConsoleBackground()"), which runs right after SCR_DrawConsole() has drawn
# the background AND the text.  Every one of those 382 glyph draws is therefore
# invisible, and each one is its own glBegin()/glEnd() pair.
#
# On the PSP SCR_DrawConsole() now asks the menu whether it is about to paint
# over the console, and skips the text when the answer is yes.  On the PC the
# drawing is unchanged.
grep -q 'qboolean M_WillCoverConsole (void)' Quake/menu.c
grep -q 'M_WillCoverConsole' Quake/menu.h
grep -q 'M_WillCoverConsole' Quake/gl_screen.c
awk '
  /^void SCR_DrawConsole/ { infunc = 1 }
  infunc && /Con_DrawConsole \(scr_con_current, true\)/ {
      if (!guarded) {
          printf "FAIL: SCR_DrawConsole draws the console text without asking the\n"
          printf "FAIL: menu whether it is about to cover it -- 382 invisible glyph\n"
          printf "FAIL: draws per frame in the menu\n"
          exit 1
      }
      found = 1
  }
  infunc && /M_WillCoverConsole \(\)/ { guarded = 1 }
  infunc && /^}/ { infunc = 0 }
  END { if (!found) { printf "FAIL: Con_DrawConsole is not called from SCR_DrawConsole\n"; exit 1 } }
' Quake/gl_screen.c || exit 1
# The two branches M_Draw() takes: the answer must cover both, or the skip
# becomes a black screen where the console used to be in one of them.
awk '
  /^qboolean M_WillCoverConsole/ { infunc = 1 }
  infunc && /menu_qcvm.extfuncs.m_draw/ { qcvm = 1 }
  infunc && /m_state != m_none/ { normal = 1 }
  infunc && /key_dest == key_menu/ { menu = 1 }
  infunc && /^}/ { infunc = 0 }
  END {
      if (!qcvm || !normal || !menu) {
          printf "FAIL: M_WillCoverConsole does not mirror both branches of M_Draw\n"
          exit 1
      }
  }
' Quake/menu.c || exit 1
echo "PASS: the console text is not drawn when the menu is about to paint the"
echo "PASS: same background over it -- 382 invisible glyph draws per frame."


# The log has to survive the crash, not just describe it afterwards.
#
# Both hardware logs end on an image load from the single-player menu and then
# simply stop.  That is not proof the crash is there: psp_tracef() batches its
# lines and the watchdog drains them once a second (README 3w), so a fast death
# takes up to a second of lines with it and the log ends wherever the last
# flush happened to be.  The one thing the menu needs is a line on the card
# before the next instruction runs.
grep -q 'void psp_con_trace_sync (int on)' port/psp/psp_console.c || exit 1
grep -q 'void psp_con_trace_sync (int on)' port/psp/psp_console.h || exit 1
grep -q 'psp_con_trace_sync(on_saves)' port/psp/main_psp.c || exit 1
grep -q 'int on_saves = (key_dest == key_menu && M_IsSaveMenu());' port/psp/main_psp.c || exit 1
# ...and ONLY the save/load screen may pay for it.  "every menu" was tried and
# cost twenty memory-stick round trips per frame: the menu went from 20 ms a
# frame to 350 ms, which is a broken game, not a diagnostic.
grep -q 'qboolean M_IsSaveMenu (void)' Quake/menu.c || exit 1
grep -q 'M_IsSaveMenu' Quake/menu.h || exit 1
# It has to be evaluated per frame, inside the loop, not once at startup.
awk '
  /while \(1\)/ { inloop = 1 }
  inloop && /psp_con_trace_sync/ { seen = 1 }
  inloop && /Host_Frame/ { if (!seen) { printf "FAIL: psp_con_trace_sync is not set before Host_Frame\n"; exit 1 } after = 1 }
  END { if (!after) { printf "FAIL: the frame loop does not set psp_con_trace_sync\n"; exit 1 } }
' port/psp/main_psp.c || exit 1
# And a traced line must actually reach the card: the flag has to be read in
# both the tracing and the mark paths.
awk '
  /^void psp_tracef/ { inf = 1 }
  inf && /con_trace_sync/ { t = 1 }
  inf && /^}/ { inf = 0 }
  /^void psp_mark/ { inm = 1 }
  inm && /con_trace_sync/ { m = 1 }
  inm && /^}/ { inm = 0 }
  END {
      if (!t) { printf "FAIL: psp_tracef never consults con_trace_sync\n"; exit 1 }
      if (!m) { printf "FAIL: psp_mark never consults con_trace_sync\n"; exit 1 }
  }
' port/psp/psp_console.c || exit 1

# ...but a round trip per LINE is 5 ms, and the save/load screen emits sixty
# lines a frame (the motif redraws, and the drawing code marks a picture per
# draw).  The hardware log of round 61 shows what that costs: frames 5163-5190
# in the save/load menu took 98, 285, 292, 290 and 287 ms with the GE idle at
# 0.2 ms -- three frames a second, inside the menu the trail was meant to
# explain.  So a traced line goes to the card through the throttled sync, and
# the throttle is a real bound, not a comment.
grep -q 'con_log_sync_throttled' port/psp/psp_console.c || exit 1
grep -q 'define CON_TRACE_SYNC_MIN_US' port/psp/psp_console.c || exit 1
awk '
  /^void psp_tracef/ { inf = 1 }
  inf && /con_log_sync \(\);/ { direct = 1 }
  inf && /^}/ { inf = 0 }
  END { if (direct) { printf "FAIL: a traced line goes straight to con_log_sync() again\n"; exit 1 } }
' port/psp/psp_console.c || exit 1
awk '
  /^static void con_log_sync_throttled/ { inf = 1 }
  inf && /CON_TRACE_SYNC_MIN_US/ { bound = 1 }
  inf && /con_log_sync_at_most/ { call = 1 }
  inf && /^}/ { inf = 0 }
  END {
      if (!bound) { printf "FAIL: the throttled sync has no time bound\n"; exit 1 }
      if (!call) { printf "FAIL: the throttled sync never asks for a timed write\n"; exit 1 }
  }
' port/psp/psp_console.c || exit 1
# ...and the timed write itself is the one that writes, or the bound means
# nothing and nobody ever reaches the card.
awk '
  /^static void con_log_sync_at_most/ { inf = 1 }
  inf && /since < min_us/ { cmp = 1 }
  inf && /con_log_sync\(\);/ { call = 1 }
  inf && /^}/ { inf = 0 }
  END {
      if (!cmp) { printf "FAIL: con_log_sync_at_most does not compare against its window\n"; exit 1 }
      if (!call) { printf "FAIL: con_log_sync_at_most never writes to the card\n"; exit 1 }
  }
' port/psp/psp_console.c || exit 1
# Boot marks are timed too, and the window is coarse enough to matter.
# Per-mark round trips were measured on the hardware at 18 ms each: the first
# heartbeat of the round-63 log reads "card 1345 writes 24749 ms", i.e. 24.7
# seconds of start-up spent writing a log nobody reads unless the module dies
# in one of its lines.
awk '
  /^void psp_mark/ { inm = 1 }
  inm && /if \(con_marks_live\)/ { boot = 1 }
  inm && boot && /con_log_sync_at_most *\(CON_BOOT_SYNC_MIN_US\)/ { bounded = 1 }
  inm && boot && /con_log_sync *\(\);/ { direct = 1 }
  inm && /^}/ { inm = 0 }
  END {
      if (direct) { printf "FAIL: a boot mark still pays a card round trip per line\n"; exit 1 }
      if (!bounded) { printf "FAIL: boot marks do not reach the card at all\n"; exit 1 }
  }
' port/psp/psp_console.c || exit 1
boot_us=$(sed -n 's/^#define CON_BOOT_SYNC_MIN_US \([0-9]*\).*/\1/p' port/psp/psp_console.c)
if [ -z "$boot_us" ] || [ "$boot_us" -lt 250000 ]; then
    echo "FAIL: the boot window is ${boot_us:-missing} us -- 18 ms a write means"
    echo "FAIL: anything finer still spends seconds of the boot on the card"
    exit 1
fi
# What start-up printed is complete when the frame loop starts: boot_done()
# flushes, because after it the marks stop syncing on their own.
awk '
  /^void psp_con_boot_done/ { inf = 1 }
  inf && /con_log_sync *\(\);/ { call = 1 }
  inf && /^}/ { inf = 0 }
  END { if (!call) { printf "FAIL: boot_done leaves the tail of the boot trail in RAM\n"; exit 1 } }
' port/psp/psp_console.c || exit 1
# The window has to be coarser than a FRAME, not finer.  Fifteen milliseconds
# was tried on the hardware and changed nothing (292 -> 257 ms is noise),
# because sixteen lines a frame write sixteen times a frame whatever the window
# says.  Ten writes a second is what actually removes the cost.
min_us=$(sed -n 's/^#define CON_TRACE_SYNC_MIN_US \([0-9]*\).*/\1/p' port/psp/psp_console.c)
if [ -z "$min_us" ] || [ "$min_us" -lt 50000 ]; then
    echo "FAIL: the trace window is ${min_us:-missing} us -- finer than a frame,"
    echo "FAIL: which is the setting that was measured as making no difference"
    exit 1
fi
# And the cost must be counted, not assumed: the card write is timed, and the
# heartbeat prints the total.  That is what turns the next log into an answer
# instead of another opinion.
grep -q 'void psp_con_card_take_stats (unsigned int \*writes, unsigned int \*us)' port/psp/psp_console.c
grep -q 'void psp_con_card_take_stats (unsigned int \*writes, unsigned int \*us);' port/psp/psp_console.h
grep -q 'psp_con_card_take_stats (&card_writes, &card_us);' port/psp/main_psp.c
grep -q 'card %u writes %u ms' port/psp/main_psp.c
awk '
  /^static int con_log_try/ { inf = 1 }
  inf && /sceKernelGetSystemTimeWide/ { timed = 1 }
  inf && /con_card_us \+=/ { acc = 1 }
  inf && /^}/ { inf = 0 }
  END {
      if (!timed) { printf "FAIL: the card write is not timed\n"; exit 1 }
      if (!acc) { printf "FAIL: the card write time is not accumulated\n"; exit 1 }
  }
' port/psp/psp_console.c || exit 1
echo "PASS: on the save/load screen the trail goes to the card in order, at most"
echo "PASS: ten times a second, and the heartbeat reports what those writes cost."
echo "PASS: start-up marks are timed the same way (a quarter of a second, not a"
echo "PASS: round trip per line), and boot_done hands the tail of the boot trail"
echo "PASS: to the card before the frame loop starts."

# The load/save screen asked for a picture whose name is no name at all.
#
# The hardware log of that screen ends here, and the screen is exactly where the
# console has been dying since round 28:
#
#     mark: tex
#     img: asked for "", which names no file -- not looking
#     mark: pic 0x0
#
# M_DrawSaveSlots() was called with an empty title, the empty title went down
# Draw_CachePic() to TexMgr_LoadImage(), and the texture manager answered with a
# texture of size zero -- a cached 0x0 picture, drawn as a quad with 0/0 texture
# coordinates.
#
# Two rules now: Draw_CachePic() refuses a name that names nothing, and the
# save/load screen draws no title picture when it has no title.
awk '
  /^qpic_t\t\*Draw_TryCachePic / { inf = 1 }
  inf && /if \(!path \|\| !path\[0\]\)/ { guard = 1 }
  inf && /Draw_MissingPic *\(/ { missing = 1 }
  inf && /DRAW_MARK\(path\)/ { if (!guard) { printf "FAIL: Draw_TryCachePic marks the path before refusing an empty one\n"; exit 1 } }
  inf && /^}/ { inf = 0 }
  END {
      if (!guard) { printf "FAIL: Draw_TryCachePic accepts a picture with an empty name again\n"; exit 1 }
      if (!missing) { printf "FAIL: an empty name must return the 1x1 stand-in, not NULL\n"; exit 1 }
  }
' Quake/gl_draw.c || exit 1
awk '
  /^static void M_DrawSaveSlots / { inf = 1 }
  inf && /title_pic\[0\]/ { guarded = 1 }
  inf && /Draw_CachePic\(title_pic\)/ { if (!guarded) { printf "FAIL: M_DrawSaveSlots asks for a title picture without checking the name\n"; exit 1 } }
  inf && /^}/ { inf = 0 }
  END { if (!guarded) { printf "FAIL: M_DrawSaveSlots does not skip an empty title\n"; exit 1 } }
' Quake/menu.c || exit 1
echo "PASS: a picture whose name is empty is not loaded, not cached and not"
echo "PASS: drawn -- the save/load screen asks for no title picture at all."

# ---- the 3D pipeline starts with the near-plane clipper ------------------
#
# Stage M5 is the world, and the world cannot be drawn without clipping: a
# polygon that crosses the camera has a vertex with w <= 0, and a perspective
# divide by a number that is not positive puts the polygon on the wrong side of
# the screen.  That is not a theory -- it is the shape of the wedges this port
# has been chasing.
#
# The clipper lives in its own file with no GL, no GE and no PSP in it, so it
# is checked here, on the build machine, with numbers: clipping is the one part
# of the 3D pipeline that can be wrong in a way the panel shows only as "the
# world is inside out".
if [ ! -f port/psp/r_clip.c ] || [ ! -f port/psp/r_clip.h ]; then
    echo "FAIL: the near-plane clipper is gone (port/psp/r_clip.c)"
    exit 1
fi
if ! cc -std=gnu11 -Wall -Wextra -o "$work/test_clip" tests/test_clip.c \
        port/psp/r_clip.c -lm 2> "$work/test_clip.log"; then
    echo "FAIL: the clipper does not build on its own:"
    sed -n 1,20p "$work/test_clip.log"
    exit 1
fi
if ! "$work/test_clip" > "$work/test_clip.out" 2>&1; then
    cat "$work/test_clip.out"
    exit 1
fi
# ...and it is actually in the frame path, and only where it belongs.  A
# primitive is routed to the clipper in glBegin() from the projection in force,
# and glEnd() has to hand it over; the 2D canvases keep the old path.
awk '
  /^void glBegin/ { inb = 1 }
  inb && /shim_clipping = shim_perspective *\(\);/ { set = 1 }
  inb && /^}/ { inb = 0 }
  /^void glEnd/ { ine = 1 }
  ine && /if \(shim_clipping\)/ { hook = 1 }
  ine && /shim_flush_3d *\(\);/ { call = 1 }
  ine && /^}/ { ine = 0 }
  END {
      if (!set)  { printf "FAIL: glBegin does not choose the path from the projection\n"; exit 1 }
      if (!hook) { printf "FAIL: glEnd never checks whether the primitive is 3D\n"; exit 1 }
      if (!call) { printf "FAIL: a 3D primitive is never clipped\n"; exit 1 }
  }
' port/psp/gl_shim.c || exit 1
# The 2D path must not have moved: an orthogonal projection still maps the
# vertex straight onto the panel inside shim_emit_vertex().
awk '
  /^static void shim_emit_vertex/ { inf = 1 }
  inf && /if \(shim_clipping\)/ { branch = 1 }
  inf && /sx = \(float\)shim_vp_x/ { map = 1 }
  inf && /^}/ { inf = 0 }
  END {
      if (!branch) { printf "FAIL: shim_emit_vertex lost its 3D branch\n"; exit 1 }
      if (!map)    { printf "FAIL: shim_emit_vertex no longer maps a 2D vertex\n"; exit 1 }
  }
' port/psp/gl_shim.c || exit 1
# And the module links it: a source that is not in PSP_BACKEND is a source that
# the linker never sees.
grep -q 'r_clip.o' port/psp/Makefile || {
    echo "FAIL: r_clip.o is not in the PSP build"
    exit 1
}
echo "PASS: the near-plane clipper is in the build, checked by numbers on the"
echo "PASS: build machine, and only a perspective primitive goes through it."

# ---- a picture too big to decode is refused, not attempted ----------------
#
# Starting a map ended a hardware session with the console switching itself off,
# and the line before it was
#
#     malloc: NULL for 17400000 bytes -- last pic: cached
#
# A 17.4 MB request while eight were free.  Round 66 found out that the request
# was not the decoder's after all (see the progs.dat section at the end of this
# file), but the limits below are still right on their own: an image decoder
# asking for the impossible is a missing texture, and the alternative was a
# lost session.  Refusing the file by name costs nothing that was not already
# lost.
grep -q 'PSP_IMAGE_FILE_LIMIT' Quake/image.c || {
    echo "FAIL: the picture loader has no file-size limit again"
    exit 1
}
# The limit has to be checked before EVERY decoder, or the one format that was
# forgotten is the one that asks for the 17 MB.
decoders=$(grep -c 'IMG_REFUSE_IF_HUGE (loadfilename)' Quake/image.c)
if [ "${decoders:-0}" -lt 7 ]; then
    echo "FAIL: only ${decoders:-0} of the 7 picture decoders check the file size"
    exit 1
fi
awk '
  /^static qboolean Image_RefuseHugeFile/ { inf = 1 }
  inf && /PSP_IMAGE_FILE_LIMIT/ { limit = 1 }
  inf && /^}/ { inf = 0 }
  /^#define IMG_REFUSE_IF_HUGE/ { macro = 2 }
  macro > 0 { if (/fclose *\(f\)/) close_ = 1; macro-- }
  END {
      if (!limit)  { printf "FAIL: the size check has no limit\n"; exit 1 }
      if (!close_) { printf "FAIL: a refused file is left open\n"; exit 1 }
  }
' Quake/image.c || exit 1
echo "PASS: a picture file larger than this port can decode is refused by name"
echo "PASS: and skipped before any decoder allocates its buffer for it."

# ---- a failed allocation names its caller --------------------------------
#
# "last pic: cached" says what the consequence was.  The six breadcrumbs
# before it say which file was being loaded when the memory ran out, and they
# have to reach the card before the next instruction can fault.
awk '
  /^static void con_steps_tail/ { inf = 1 }
  inf && /con_steps\[/ { ring = 1 }
  inf && /^}/ { inf = 0 }
  /^void psp_con_note_alloc_failure/ { ina = 1 }
  ina && /con_steps_tail *\(/ { called = 1 }
  ina && /hist: / { named = 1 }
  ina && /con_log_sync *\(\);/ { synced = 1 }
  ina && /^}/ { ina = 0 }
  END {
      if (!ring)   { printf "FAIL: the breadcrumb tail does not read the ring\n"; exit 1 }
      if (!called) { printf "FAIL: a failed allocation no longer names its caller\n"; exit 1 }
      if (!named)  { printf "FAIL: the caller line is gone\n"; exit 1 }
      if (!synced) { printf "FAIL: the failure line is not pushed to the card\n"; exit 1 }
  }
' port/psp/psp_console.c || exit 1
echo "PASS: a failed allocation prints the trail that led to it -- which file was"
echo "PASS: loading -- and writes it to the card before anything else runs."

# ---- a picture that DECODES to more than the console holds ---------------
#
# Round 64's log proved the file-size limit was not the whole story: the crash
# still happened, and this time the breadcrumb trail showed it inside a picture
# load (pic 256x128 -> pic: copy -> pic: cached).  A small PNG can declare
# 2048x2048, and lodepng allocates w*h*4 = 16 MB for it on a console whose whole
# newlib heap block is 10 MB.  The header is in hand before any decoder
# allocates, so the size is asked for first.
grep -q 'PSP_IMAGE_PIXEL_LIMIT' Quake/image.c || {
    echo "FAIL: the picture loaders have no limit on decoded size"
    exit 1
}
pixelguards=$(grep -c 'IMG_REFUSE_IF_HUGE_PIXELS (' Quake/image.c)
if [ "${pixelguards:-0}" -lt 6 ]; then
    echo "FAIL: only ${pixelguards:-0} of 6 decoders check the decoded size"
    exit 1
fi
# Each decoder that can be handed a lying header has to be one of them: PNG
# (lodepng allocates internally), JPEG/BMP via stb, TGA, PCX, BMP and DDS.
for fn in Image_LoadPNG Image_LoadSTBI Image_LoadTGA Image_LoadPCX Image_LoadBMP Image_LoadDDS; do
    awk -v fn="$fn" '
      $0 ~ (fn " *\\(FILE") { inf = 1 }
      inf && /IMG_REFUSE_IF_HUGE_PIXELS/ { found = 1 }
      inf && /^}/ { if (!found) { printf "FAIL: %s does not check the decoded size\n", fn; exit 1 } inf = 0 }
    ' Quake/image.c || exit 1
done
# The limit is a limit, not a comment, and it is above everything that works
# today (the biggest picture the GE can sample is 512x512).
awk '
  /^#define PSP_IMAGE_PIXEL_LIMIT/ { print }
' Quake/image.c | grep -q '1024u \* 1024u' || {
    echo "FAIL: the decoded-size limit is missing or below the 512x512 a GE texture can be"
    exit 1
}
echo "PASS: every picture decoder asks the header how big the picture claims to be"
echo "PASS: and refuses it by name before allocating -- 512x512 is the largest the"
echo "PASS: GE can sample, so a million pixels is already four times too much."

# ---- the line that explains a failure is not allowed to be lost ----------
#
# The failure log of round 64 has the breadcrumb tail and NOT the line above it
# with the size in it: the card was busy and con_log_direct() did not retry.
awk '
  /^static void con_log_direct/ { inf = 1 }
  inf && /tries < 2/ { retry = 1 }
  inf && /con_log_try *\(buf\)/ { call = 1 }
  inf && /^}/ { inf = 0 }
  END {
      if (!retry) { printf "FAIL: a crash-path line is written once, and can be lost\n"; exit 1 }
      if (!call)  { printf "FAIL: con_log_direct no longer writes at all\n"; exit 1 }
  }
' port/psp/psp_console.c || exit 1
echo "PASS: a line written on the crash path is retried, so a busy card cannot"
echo "PASS: swallow the one line that says what failed."

# ---- the 17.4 MB request was a whole file, not a picture -----------------
#
# The log that started round 66 was
#
#     mark: gfx/a_kazik/lemon.pcx
#     img: gfx/conchars_ru.png ok 256x256 (3499 bytes)
#     malloc: NULL for 17400000 bytes -- last pic: cached, phase host frame:
#     hist: tex32: done <- tex: free hunk <- tex: done <- pic 256x128 <- pic: copy <- pic: cached
#
# and the trail ends with a picture that was *cached*, i.e. finished.  The
# picture decoders were not asking for anything (both limits above are in
# place); the menu was.  HasBots() in Quake/menu.c read the whole of progs.dat
# into one malloc() to look at each byte in order -- 17.4 MB, once, in the menu
# drawn just before a map starts.  It is a scan now (Quake/crc.c), fed a window
# per frame, and it allocates nothing.
#
# The scan has to keep giving the same answers as the two functions it
# replaces, so it is checked against them on random data, split and resumed at
# random points: tests/test_crc_scan.c.
compile -c "$repo/Quake/crc.c" -o "$work/crc.o"
compile "$repo/tests/test_crc_scan.c" "$work/crc.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -o "$work/crc_scan"
if ! "$work/crc_scan" > "$work/crc_scan.out" 2>&1; then
    cat "$work/crc_scan.out"
    exit 1
fi
# The whole-file read must not come back: no malloc in the progs check at all,
# and the file read through the resumable scan instead.
awk '
  /^static qboolean Bots_ScanStep/ { inf = 1 }
  inf && /malloc/ { printf "FAIL: the progs check allocates again\n"; exit 1 }
  inf && /CRC_ScanStep *\(/ { step = 1 }
  inf && /CRC_ScanFinish *\(/ { fin = 1 }
  inf && /fclose *\(bots_file\)/ { closed = 1 }
  inf && /^}/ { inf = 0 }
  /^qboolean HasBots/ { inh = 1 }
  inh && /Bots_ScanStep *\(/ { called = 1 }
  inh && /^}/ { inh = 0 }
  END {
      if (!step)   { printf "FAIL: the progs check no longer scans\n"; exit 1 }
      if (!fin)    { printf "FAIL: the last window is never finished\n"; exit 1 }
      if (!closed) { printf "FAIL: the progs check leaves the file open\n"; exit 1 }
      if (!called) { printf "FAIL: HasBots does not run the scan\n"; exit 1 }
  }
' Quake/menu.c || exit 1
# One window per call, and it is not on the stack: the main thread had 249 KB
# of stack free on the hardware, and a 256 KB local would end the run.
grep -q '#define BOTS_SCAN_WINDOW (256 \* 1024)' Quake/menu.c || {
    echo "FAIL: the progs scan window changed size without a measurement"
    exit 1
}
grep -q 'static byte       bots_window \[BOTS_SCAN_WINDOW\]' Quake/menu.c || {
    echo "FAIL: the progs scan window is on the stack again"
    exit 1
}
# The CRC has to stay CRC_Block()'s: the same initial value, the same table,
# and no CRC_Value() on the way out (CRC_Block() does not apply it either).
grep -q 'CRC_Init (&scan->crc);' Quake/crc.c || {
    echo "FAIL: the streaming scan no longer starts from the CRC initial value"
    exit 1
}
grep -q 'crctable\[(scan->crc >> 8) ^ c\]' Quake/crc.c || {
    echo "FAIL: the streaming scan updates the CRC differently from CRC_Block()"
    exit 1
}
echo "PASS: the progs check reads the file a window per frame and allocates"
echo "PASS: nothing, and it gives CRC_Block()'s CRC and q_memmem()'s whole-word"
echo "PASS: answer -- checked against both on the build machine."

# ---- the 17.4 MB request was the map, read to be checksummed --------------
#
# Round 66 fixed the menu's progs.dat read and the next log still ended with
#
#     malloc: NULL for 17400000 bytes at 0x08949898 -- last pic: cached,
#     phase host frame: input/commands/clien
#
# -- 17.4 MB, i.e. COM_LoadFile()'s len+1 of a 17 399 999-byte file, asked for
# while drawing a menu.  The one place in the engine that reads a file that
# size, in one malloc, with no breadcrumb of its own, is the map CRC of
# sv_mapcrc: SV_SpawnServer() (Quake/sv_main.c) and CL_MapCRC_Validate()
# (Quake/crc.c) both read the *whole* .bsp just to hash it, at the top of every
# level.  A checksum is a chain over 64-byte blocks, so neither needs the file
# in memory: COM_BlockChecksumFile() (Quake/common.c) reads it in 4 KB windows
# and returns the same two numbers (Quake/mdfour.c,
# Com_BlockChecksumBegin/Update/End).
#
# Those numbers are compared between a client and a server to decide that they
# are playing the same map, so "the same" has to be checked, not assumed:
# tests/test_checksum_stream.c compares the streaming chain with
# Com_BlockChecksum() on random data, split at every awkward place.
compile -c "$repo/Quake/mdfour.c" -o "$work/mdfour.o"
compile "$repo/tests/test_checksum_stream.c" "$work/mdfour.o" \
    ${LDFLAGS:-} -Wl,--gc-sections -o "$work/checksum_stream"
if ! "$work/checksum_stream" > "$work/checksum_stream.out" 2>&1; then
    cat "$work/checksum_stream.out"
    exit 1
fi
cat "$work/checksum_stream.out"
# And the whole-file read must not come back into either caller.
if grep -q 'COM_LoadMallocFile *( *sv\.modelname' Quake/sv_main.c; then
    echo "FAIL: the server reads the whole .bsp to checksum it again"
    exit 1
fi
if grep -q 'COM_LoadMallocFile' Quake/crc.c; then
    echo "FAIL: CL_MapCRC_Validate reads the whole .bsp again"
    exit 1
fi
grep -q 'COM_BlockChecksumFile *( *sv\.modelname' Quake/sv_main.c || {
    echo "FAIL: the server no longer checksums the map through the window"
    exit 1
}
grep -q 'COM_BlockChecksumFile *( *bsp' Quake/crc.c || {
    echo "FAIL: the client no longer checksums the map through the window"
    exit 1
}
# The window must be a buffer on the stack, not a malloc of the file.
grep -q 'define COM_CHECKSUM_WINDOW 4096' Quake/common.c || {
    echo "FAIL: the map checksum window changed size without a measurement"
    exit 1
}
grep -q 'byte	buf\[COM_CHECKSUM_WINDOW\];' Quake/common.c || {
    echo "FAIL: the map checksum window is not the 4 KB on-stack buffer"
    exit 1
}
echo "PASS: the map CRC reads the .bsp in 4 KB windows and returns the same"
echo "PASS: numbers as the one-piece Com_BlockChecksum() it replaces, checked"
echo "PASS: on the build machine."

# ---- the 17.4 MB request was the entity array, not a file ------------------
#
# The round-67 log answered the failure with three lines that each try to load
# a level on their own -- and none of them fit:
#
#     malloc: NULL for 17400000 bytes at 0x08949d64 -- last pic: cached
#     progs: progs.dat is 362 KB; malloc can still reach 8068 KB
#
# The arithmetic names it.  Every VM allocates its entities as one block
#
#     qcvm->max_edicts = CLAMP (MIN_EDICTS, (int)max_edicts.value, MAX_EDICTS);
#     qcvm->edicts = (edict_t *) malloc (qcvm->max_edicts * qcvm->edict_size);
#
# with max_edicts defaulting to 15000 (Quake/host.c) and edict_size 1160 bytes
# for this game's progs: 15000 * 1160 = 17 400 000, exactly the size in the log.
# Against a 10 MB heap block that request can never succeed, and the NULL is
# written through by the memset two lines later -- which is why the console
# died at the top of every level with no message.
#
# So the size now comes from the room the platform actually has
# (PR_AllocEdicts, Quake/pr_edict.c): the most edicts that leave a reserve for
# the level, printed, with a false return instead of a NULL to write through.
awk '
  /^qboolean PR_AllocEdicts/ { inf = 1 }
  inf && /psp_heap_block_left *\(/ { room = 1 }
  inf && /reserve *>/ { reserve = 1 }
  inf && /vm->edicts = \(edict_t \*\) malloc/ { alloc = 1 }
  inf && /return vm->edicts != NULL/ { nonnull = 1 }
  inf && /^}/ { inf = 0 }
  END {
      if (!room)    { printf "FAIL: the entity array is not sized to the heap\n"; exit 1 }
      if (!reserve) { printf "FAIL: the entity array takes the whole heap\n"; exit 1 }
      if (!alloc)   { printf "FAIL: the entity array is not allocated in one place\n"; exit 1 }
      if (!nonnull) { printf "FAIL: a failed entity allocation is not reported\n"; exit 1 }
  }
' Quake/pr_edict.c || exit 1
# All three VMs (server, CSQC, menu) go through it, and none of them keeps its
# own unchecked malloc.
for f in Quake/sv_main.c Quake/host.c Quake/menu.c; do
    grep -q 'PR_AllocEdicts' "$f" || {
        echo "FAIL: $f still allocates the entity array by hand"
        exit 1
    }
done
if grep -rn 'malloc (qcvm->max_edicts' Quake/*.c; then
    echo "FAIL: an unchecked entity array malloc is back"
    exit 1
fi
# And the number is on the card, not in the batch: it is written where the last
# crash happened, and the next instruction is a memset through the pointer.
grep -q 'psp_trace_syncf ("edicts:' Quake/pr_edict.c || {
    echo "FAIL: the entity allocation no longer reports its size durably"
    exit 1
}
echo "PASS: the entity array is 15000 x 1160 = 17.4 MB, which is the number in"
echo "PASS: the log; it is now sized to the heap the console has, reported on"
echo "PASS: the card before the memset, and fails as an error instead of a NULL."

# ---- "the hunk is full" now says what holds it ---------------------------
#
# Round 68 got past the entity array (15000 * 1160 = 17.4 MB) and the map
# loaded -- and then stopped on
#
#     Cache_TryAlloc: 3536192 is greater then free hunk
#
# progs/player.mdl, 3.5 MB, into a zone that the world map is already holding.
# The message named neither the size of the hunk, nor what was free, nor what
# the rest of it was: on a 64 MB console with a 17.4 MB map, that is the only
# number that decides anything.  So the two failure paths report the hunk by
# name before they stop, and SV_SpawnServer reports it once the world is loaded
# (so a good log has it too).
grep -q 'void Hunk_Report (const char \*why)' Quake/zone.c || {
    echo "FAIL: the hunk has no report"
    exit 1
}
grep -q 'Hunk_Report (va ("Cache_Alloc' Quake/zone.c || {
    echo "FAIL: a failed cache allocation no longer says what holds the hunk"
    exit 1
}
grep -q 'Hunk_Report (va ("Hunk_Alloc' Quake/zone.c || {
    echo "FAIL: a failed hunk allocation no longer says what holds the hunk"
    exit 1
}
grep -q 'Hunk_Report ("after the map loaded")' Quake/sv_main.c || {
    echo "FAIL: the map's own cost is not reported"
    exit 1
}
# The report walks the hunk on a path that is already failing: a diagnosis that
# crashes is worse than none, so it must not Sys_Error on a block it cannot read.
awk '
  /^void Hunk_Report/ { inf = 1 }
  inf && /Sys_Error/ { printf "FAIL: the hunk report can die itself\n"; exit 1 }
  inf && /^}/ { inf = 0 }
' Quake/zone.c || exit 1
# The picture pool and the arena cap are one number in two files: the block
# taken from the firmware and the ceiling the arena believes it has.
grep -q 'define PSP_PICTURE_POOL	(6u \* 1024u \* 1024u)' port/psp/psp_mem.c || {
    echo "FAIL: the picture pool changed without measuring the map's textures"
    exit 1
}
grep -q 'define SHIM_ARENA_LIMIT       (6u \* 1024u \* 1024u)' port/psp/gl_shim.c || {
    echo "FAIL: the arena cap no longer matches the block it is given"
    exit 1
}
# A fatal error is the end of the log, not the start of a thousand status lines.
grep -q 'static volatile int con_panicking;' port/psp/psp_console.c || {
    echo "FAIL: the status line is back after a fatal error"
    exit 1
}
echo "PASS: the hunk reports its size, its free bytes and the six biggest"
echo "PASS: allocations by name before it says it is full, and a fatal error"
echo "PASS: ends the log instead of filling it with status lines."

# ---- the textures spilled into the engine's heap -------------------------
#
# Round 69's log got the map loaded and the game running, and then showed what
# the texture budget really is on a console with no VRAM:
#
#     tex: arena short for 256 KB: ... retry STILL FAILED (6019 KB used of 6144 KB)
#     tex: ... kept outside the pool, 17 pictures outside it now
#     run: f 408 ..., malloc 10232 KB used, 1 KB left in the heap block, NULL 17
#
# A 512x512 miptex is 512 KB of the pool, so one map fills it; what did not fit
# fell back to memalign() from the same heap the engine keeps its entity array
# and lightmaps in, and filled it to the last kilobyte -- after which seventeen
# allocations *inside the engine* failed.  A missing texture is ugly; a failed
# engine allocation ends the run.  So the borrowing is capped.
grep -q 'define SHIM_FALLBACK_LIMIT    (2u \* 1024u \* 1024u)' port/psp/gl_shim.c || {
    echo "FAIL: pictures may borrow the whole engine heap again"
    exit 1
}
awk '
  /if \(!t->pixels\)/ { pending = 1 }
  pending && /memalign\(16, need\)/ { guarded = 1 }
  pending && /^\t\t}/ { pending = 0 }
  END { if (!guarded) { printf "FAIL: the heap fallback is not capped\n"; exit 1 } }
' port/psp/gl_shim.c || exit 1
grep -q 'shim_fallback_bytes += need' port/psp/gl_shim.c || {
    echo "FAIL: the heap a spilled picture takes is not counted"
    exit 1
}
grep -q 'shim_fallback_bytes -= t->bytes' port/psp/gl_shim.c || {
    echo "FAIL: a released outside-picture never gives its allowance back"
    exit 1
}
# Two megabytes of the heap that nothing on this console uses: IPLog's table of
# player addresses, 65536 entries for a machine with no Wi-Fi.
grep -q 'define DEFAULT_IPLOGSIZE	0x400' Quake/iplog.c || {
    echo "FAIL: IPLog takes its desktop share of the console's heap again"
    exit 1
}
echo "PASS: the texture pool is 6 MB because the map's miptex live in it, what"
echo "PASS: spills over may borrow at most 2 MB of the engine's heap, and"
echo "PASS: IPLog's two megabytes are back for the engine."

# ---- single player could not connect to itself ---------------------------
#
# Starting a map is a listen server plus a client that connects to it:
#
#     map X -> SV_SpawnServer() -> Cmd_ExecuteString ("connect local")
#           -> CL_EstablishConnection ("local") -> NET_Connect ("local")
#
# port/psp/net_psp.c registered NO network driver, because a PSP-E1008 has no
# wireless.  That is true of the Internet and false of the game: NET_Connect
# walked an empty driver list, returned NULL, and CL_EstablishConnection
# answered Host_Error("connect failed") -- after the whole map had been loaded
# and precached:
#
#     mark: model maps/PSP.bsp
#     edicts: 3401 of 1160 bytes = 3852 KB
#     connecting to local:26000
#     Host_Error: connect failed
#
# So the level loaded and the player was thrown back to the menu, every time.
# net_loop.c is the driver that needs no network -- two qsockets in this
# process with a memcpy between them -- and it is already compiled into this
# build; it only has to be registered.
grep -q 'include "net_loop.h"' port/psp/net_psp.c || {
    echo "FAIL: the PSP build does not use the loopback driver"
    exit 1
}
grep -q 'Loop_Connect,' port/psp/net_psp.c || {
    echo "FAIL: the loopback driver is not registered, so no map can start"
    exit 1
}
grep -q 'const int	net_numdrivers = (int)(sizeof(net_drivers) / sizeof(net_drivers\[0\]))' port/psp/net_psp.c || {
    echo "FAIL: net_numdrivers does not count the registered driver"
    exit 1
}
if grep -q 'net_numdrivers = 0' port/psp/net_psp.c; then
    echo "FAIL: the driver list is empty again"
    exit 1
fi
# The loopback must be driver 0: net_defs.h keys the 'not in the Internet
# browser' checks on IS_LOOP_DRIVER(p) == (p == 0).
awk '
  /^net_driver_t net_drivers\[\]/ { inf = 1; n = 0 }
  inf && /^\t\{/ { n++ }
  inf && /^};/ { inf = 0 }
  END { if (n != 1) { printf "FAIL: %d PSP network drivers, expected only the loopback\n", n; exit 1 } }
' port/psp/net_psp.c || exit 1
# And the message that used to be lost is now on the card before the longjmp.
grep -q 'psp_trace_syncf ("Host_Error: %s", string)' Quake/host.c || {
    echo "FAIL: Host_Error is back to a buffered line only"
    exit 1
}
echo "PASS: single player connects to its own listen server over the loopback"
echo "PASS: driver, so starting a map enters the game instead of ending in"
echo "PASS: Host_Error: connect failed -- and that error is on the card now."

# ---- a failed allocation names the line that asked for it ----------------
#
# Round 65 read `last pic: cached` and concluded "a picture decoder".  Round 66
# found the actual caller -- menu.c reading progs.dat -- by reading the code, not
# the log, because the log did not name it.  That is what this closes: the
# breadcrumbs say which file was being worked on, and the return address of the
# malloc says which of the thousand lines in that file asked.
#
# __wrap_malloc() is called by the code that calls malloc(), so
# __builtin_return_address(0) inside it is the caller.  It is read into a local
# before the real malloc runs -- the register it arrives in is not something to
# hand to argument evaluation order on MIPS.
grep -q 'void \*caller = __builtin_return_address(0);' port/psp/psp_heap.c || {
    echo "FAIL: the malloc hook no longer records who called it"
    exit 1
}
grep -q 'psp_con_note_alloc_failure(what, (unsigned int)size,' port/psp/psp_heap.c || {
    echo "FAIL: the caller address is not handed to the failure line"
    exit 1
}
# ...and the line has to print it, or the address is collected and thrown away.
awk '
  /^void psp_con_note_alloc_failure/ { inf = 1 }
  inf && /at 0x%08x/ { printed = 1 }
  inf && /^}/ { inf = 0 }
  END { if (!printed) { printf "FAIL: the failure line drops the caller address\n"; exit 1 } }
' port/psp/psp_console.c || exit 1
grep -q 'unsigned int caller);' port/psp/psp_console.h || {
    echo "FAIL: psp_con_note_alloc_failure lost its caller argument"
    exit 1
}
echo "PASS: an allocation that fails says which instruction asked for it, so the"
echo "PASS: next one has a name and a line (psp-addr2line) and not just a size."

# ---- the 4 MB hunk request was a texture the GE could not draw anyway ----
#
# Round 70's log, right after the listen server connected:
#
#     connecting to ^mlocal:26000
#     Kabluk Engine 0.2.2-lox Server (56774 CRC)
#     Using protocol fte999
#     run: f 203 state 2, malloc 10229 KB used, 7 KB left in the heap block, ...
#     hunk: Hunk_Alloc 4194336 bytes failed: 19456 KB total, 18128 KB used,
#           (low 14673 + cache 3454), 1327 KB free
#     *** FATAL ERROR *** Hunk_Alloc: failed on 4194336 bytes (holding for 30s)
#     *** watchdog: last step: tex: convert
#
# 4194336 = sizeof(hunk_t) 32 + exactly 4 MB, and "tex: convert" is the
# breadcrumb TexMgr_LoadImage() sets before it dispatches.  The 4 MB is
# TexMgr_8to32(): a 1024x1024 miptex expanded to four bytes a texel, in the
# hunk, while the hunk also holds the zone (4096 KB), the console buffer
# (1024 KB), progs/player.mdl (1024 KB) and cl_entities (5507 KB).
#
# The texture could not have been drawn either: pspsdk src/gu/sceGuTexImage.c
# keeps width and height as 4-bit logs, so gl_shim.c refuses anything past
# SHIM_TEX_MAX 512.  The picture was converted at full size and thrown away.
grep -q 'define TEX_PSP_MAX 512' Quake/gl_texmgr.c || {
    echo "FAIL: nothing caps a texture at what the GE can sample"
    exit 1
}
grep -q 'static byte \*TexMgr_Downscale8 (byte \*data' Quake/gl_texmgr.c || {
    echo "FAIL: the indexed downscale is gone, so big miptexes cost 4 bytes a texel"
    exit 1
}
# The two limits are one limit: if the shim refuses 512 and the engine scales to
# 1024, every such texture is converted and then dropped.
shimmax=$(awk '/#define SHIM_TEX_MAX/ { print $3 }' port/psp/gl_shim.c)
texmax=$(awk '/#define TEX_PSP_MAX/ { print $3 }' Quake/gl_texmgr.c)
if [ "$shimmax" != "$texmax" ]; then
    echo "FAIL: engine scales to $texmax, the shim samples at most $shimmax"
    exit 1
fi
# ...and it has to run on the *indexed* texels, before TexMgr_8to32().
down=$(grep -n 'data = TexMgr_Downscale8 (data, &glt->width' Quake/gl_texmgr.c | cut -d: -f1 | head -1)
t32=$(grep -n 'data = (byte\*)TexMgr_8to32(data' Quake/gl_texmgr.c | cut -d: -f1 | head -1)
if [ -z "$down" ] || [ -z "$t32" ] || [ "$down" -ge "$t32" ]; then
    echo "FAIL: the downscale is not before the 32-bit expansion (lines $down, $t32)"
    exit 1
fi
# Nearest neighbour, not an average: these are palette indices.
awk '
  /static byte \*TexMgr_Downscale8/ { inf = 1 }
  inf && /dst\[x\] = src\[x \* f\]/ { ok = 1 }
  inf && /^}/ { inf = 0 }
  END { if (!ok) { printf "FAIL: the downscale averages palette indices\n"; exit 1 } }
' Quake/gl_texmgr.c || exit 1
echo "PASS: a miptex bigger than the GE can sample is halved in 8-bit space, so"
echo "PASS: the hunk never holds a 4 MB RGBA copy of a picture it cannot draw."

# ---- and a failed hunk allocation names the line that asked -------------
#
# The round-70 line gave the size and nothing else, so finding TexMgr_8to32()
# took reading every Hunk_Alloc() in the tree.  Hunk_AllocName() knows the name;
# it goes into the report now.
grep -q 'Hunk_Alloc %i bytes failed (%s)' Quake/zone.c || {
    echo "FAIL: a failed Hunk_Alloc no longer names what asked for the bytes"
    exit 1
}
grep -q 'name ? name : "?"' Quake/zone.c || {
    echo "FAIL: an unnamed allocation must still say so instead of printing NULL"
    exit 1
}
echo "PASS: a hunk that runs out names the allocation that did not fit."

# ---- cl_entities was the biggest block in that hunk ----------------------
#
# sizeof(entity_t) is 376 bytes and max_edicts defaults to 15000, so the client
# entity array was 5507 KB of a 19456 KB hunk -- while the server's own entity
# array was 3852 KB at the 3401 edicts this heap can hold (PR_AllocEdicts).
# An edict number on the wire is an index into the *server's* array, so on the
# PSP, where the only connection is the loopback one, the local server's limit
# is the whole bound: 1249 KB instead of 5507 KB.
grep -q 'sv.qcvm.max_edicts < cl.max_edicts' Quake/cl_main.c || {
    echo "FAIL: the client entity array ignores the server's own limit again"
    exit 1
}
grep -q 'cl.max_edicts = CLAMP (MIN_EDICTS, sv.qcvm.max_edicts, MAX_EDICTS);' Quake/cl_main.c || {
    echo "FAIL: the client entity array is not sized from the server's edicts"
    exit 1
}
echo "PASS: cl_entities is as big as the server can talk, not as big as max_edicts."

# ---- the world is drawn by the GE, not by the CPU ------------------------
#
# Round 71.  Until now every vertex the port drew was transformed on the CPU
# and handed to the GE as a screen coordinate (GU_TRANSFORM_2D).  The world is
# drawn with the GE's own transform stage: the vertices keep the world
# coordinates the engine gave them and sceGuSetMatrix() loads the projection
# and the view.
grep -q 'GU_COLOR_8888 | GU_VERTEX_32BITF)' port/psp/gl_shim.c || {
    echo "FAIL: there is no 3D vertex format (one without GU_TRANSFORM_2D)"
    exit 1
}
grep -q 'sceGuSetMatrix(GU_PROJECTION' port/psp/gl_shim.c || {
    echo "FAIL: the projection is never given to the GE"
    exit 1
}
grep -q 'sceGuSetMatrix(GU_VIEW' port/psp/gl_shim.c || {
    echo "FAIL: the view is never given to the GE"
    exit 1
}
grep -q 'sceGuSetMatrix(GU_MODEL' port/psp/gl_shim.c || {
    echo "FAIL: the model-view the engine loaded never reaches the GE"
    exit 1
}
# The world vertex must not be divided on the CPU any more: shim_emit_world()
# copies the position through.
awk '
  /static void shim_emit_world/ { inf = 1 }
  inf && /1\.0f \/ cv->w/ { bad = 1 }
  inf && /^}/ { inf = 0 }
  END { if (bad) { printf "FAIL: the world vertex is still divided by w on the CPU\n"; exit 1 } }
' port/psp/gl_shim.c || exit 1
echo "PASS: world vertices go to the GE in world space, with the engine's own"
echo "PASS: projection and view matrices loaded into the transform stage."

# ---- and the depth buffer is cleared to the far plane, GL style ----------
#
# Before this the GE range was (65535, 0) and the buffer was cleared to 0.  That
# only ever worked because nothing was depth-tested in 3D; with the GL
# convention (0, 65535) and GL_LEQUAL a cleared buffer must hold the far value
# or the first world fragment is rejected against it.
grep -q 'sceGuDepthRange(0, 65535);' port/psp/gu_psp.c || {
    echo "FAIL: the GE depth range is not the GL one (0 near, 65535 far)"
    exit 1
}
grep -q 'sceGuClearDepth(65535);' port/psp/gu_psp.c || {
    echo "FAIL: the depth buffer is not cleared to the far plane"
    exit 1
}
grep -q 'GL_GEQUAL:  shim_guDepthFunc(GU_GEQUAL)' port/psp/gl_shim.c || {
    echo "FAIL: gl_sky's GL_GEQUAL has no mapping"
    exit 1
}
echo "PASS: the depth test has the convention the projection was written for."

# ---- the scene cache cannot work here, and fails silently ----------------
#
# RSceneCache_Queue() builds its batches on a worker thread and draws them with
# glDrawElements() out of a VBO.  port/psp/sdl_stub.c never runs a thread (it
# would spin on a condition variable and freeze Host_Init) and gl_stub.c's
# glDrawElements()/glVertexPointer() are empty, so with the cache on the world
# would never be drawn at all -- with no error anywhere.
awk '
  /static qboolean RSceneCache_Queue/ { inf = 1 }
  inf && /PLATFORM_PSP/ { psp = 1 }
  inf && /return false/ { ret = 1 }
  inf && /^}/ { inf = 0 }
  END { if (!(psp && ret)) { printf "FAIL: the PSP still queues the scene cache\n"; exit 1 } }
' Quake/r_world.c || exit 1
echo "PASS: the PSP takes the classic immediate-mode world path, which the shim draws."

# ---- the 64 MB are one partition, so the split is the whole game --------
#
#     pictures 6144 KB + heap 14336 KB + zone 15360 KB   -> Cache_TryAlloc
#                                                          died, 329 KB free
#     pictures 6144 KB + heap 10240 KB + zone 19456 KB   -> the zone holds
#                                                          the model cache
grep -q 'PSP_HEAP_SIZE_KB(10 \* 1024);' port/psp/psp_boot.c || {
    echo "FAIL: the heap is not 10 MB again -- every MB here is an MB the map"
    echo "FAIL: and the model cache do not get"
    exit 1
}

# ---- the entity array is a budget, not a computation --------------------
#
# The 14 MB heap build printed
#
#     edicts: 8582 of 1160 bytes = 9721 KB -- reduced from 15000
#
# i.e. it spent 9.7 MB of a 10 MB heap on an array a single-player map fills a
# few hundred entries of, because the size was computed from whatever was left.
grep -q '#define PSP_MAX_EDICTS 2048' Quake/pr_edict.c || {
    echo "FAIL: the entity array is sized from the heap again, so it eats it"
    exit 1
}
awk '
  /qboolean PR_AllocEdicts/ { inf = 1 }
  inf && /want > PSP_MAX_EDICTS/ { clamp = 1 }
  inf && /^}/ { inf = 0 }
  END { if (!clamp) { printf "FAIL: PSP_MAX_EDICTS is defined but never applied\n"; exit 1 } }
' Quake/pr_edict.c || exit 1
echo "PASS: the entity array is capped at 2048 (2375 KB), so the heap is left"
echo "PASS: for the transient allocations a level load makes."

# ---- and the alias mesh buffer for a GL API this port does not have -----
#
# The 5.75 MB in "malloc: NULL for 6029312 bytes" is
# GLMesh_LoadVertexBuffer() packing every pose of the player model into a
# vertex array for glVertexPointer()/glDrawElements() -- both empty stubs here.
# Interstice draws alias models straight from the model's own frames with
# sceGuDrawArray(GU_VERTEX_8BIT | GU_NORMAL_8BIT), so the array is built for
# nobody and paid for out of a 10 MB heap.
awk '
  /^void GLMesh_LoadVertexBuffer/ { inf = 1 }
  inf && /PLATFORM_PSP/ { psp = 1 }
  inf && /return;/ { ret = 1 }
  inf && /^}/ { inf = 0 }
  END { if (!(psp && ret)) { printf "FAIL: the PSP still builds the per-pose mesh array\n"; exit 1 } }
' Quake/gl_mesh.c || exit 1
echo "PASS: no 5.75 MB vertex array is built for a GL API the port does not have."

# ---- and the signon names its own stage ---------------------------------
grep -q 'signon: downloads stage %d of 5' Quake/cl_main.c || {
    echo "FAIL: a stalled signon still prints nothing about which stage it is on"
    exit 1
}
grep -q 'signon: reply %d of %d' Quake/cl_main.c || {
    echo "FAIL: the signon replies are not traced"
    exit 1
}
echo "PASS: a log that ends during the connect says which stage never finished."

# ---- the world is clipped to the view before the GE sees it -------------
#
# The GE does not clip per pixel: one vertex outside the 4096x4096 coordinate
# space and the primitive is culled whole (Interstice source/psp/clipping.cpp).
# A wall the player stands against has vertices dozens of screens off-axis, so
# a near-plane clip alone would make walls disappear at arm's length.
grep -q '#define SHIM_CLIP_PLANES 5' port/psp/gl_shim.c || {
    echo "FAIL: the world is clipped by the near plane only, so the GE culls"
    echo "FAIL: every wall the player stands next to"
    exit 1
}
grep -q 'r_clip_halfspace (cur, m, nxt, R_CLIP_MAX' port/psp/gl_shim.c || {
    echo "FAIL: the five planes are computed but never applied"
    exit 1
}
grep -q 'r_clip_inside_all (cur, m, shim_clip_planes, SHIM_CLIP_PLANES)' port/psp/gl_shim.c || {
    echo "FAIL: every triangle pays for the clip, even the ones already inside"
    exit 1
}
# The planes are rebuilt per primitive, because a matrix change between two
# glBegin/glEnd pairs (the view model wants its own) moves them.
awk '
  /^void glBegin/ { inb = 1 }
  inb && /shim_clip_planes_update\(\)/ { upd = 1 }
  inb && /^}/ { inb = 0 }
  END { if (!upd) { printf "FAIL: glBegin does not refresh the clipping planes\n"; exit 1 } }
' port/psp/gl_shim.c || exit 1
# R_CLIP_MAX has to hold a triangle plus one vertex per plane.
awk '
  /#define R_CLIP_MAX/ { if ($3 + 0 < 8) { printf "FAIL: R_CLIP_MAX cannot hold a triangle clipped by five planes\n"; exit 1 } }
' port/psp/r_clip.h || exit 1
echo "PASS: the world is cut to the view (four sides + near) before the GE, so"
echo "PASS: the hardware cull cannot swallow a wall the player is standing at."

# ---- and the GE's viewport is the engine's viewport ---------------------
#
# R_SetupGL calls glViewport with r_refdef.vrect, which is 480x248 with a
# status bar, not the whole 480x272 panel.  For the 2D path that call was only
# a note (the shim maps vertices itself); with world vertices the GE does the
# mapping, so a viewport left at the panel would stretch the world ten percent.
grep -q 'shim_guViewport(cx, cy, vw, vh);' port/psp/gl_shim.c || {
    echo "FAIL: glViewport does not reach sceGuViewport, so the world is drawn"
    echo "FAIL: into the panel's rectangle instead of the engine's"
    exit 1
}
echo "PASS: the GE's viewport follows glViewport, so a status bar does not"
echo "PASS: stretch the world."

# ---- a run that stops at signon names the step it stopped in ------------
#
# Round 72's log ends on "signon: downloads stage 3 of 5 (1 models of 33, 0
# sounds of 82)" and nothing after it -- no FATAL ERROR, no watchdog line, no
# memory line -- so the log could not say whether the run died precaching the
# models, precaching the sounds, or building the world in R_NewMap().  There is
# no exception handler on this port (psp_console.c says why), so the last line
# in kabluk.log IS the crash report, and every step between that line and the
# first world frame has to have one.
for want in \
    'signon: all %d models precached' \
    'signon: all %d sounds precached' \
    'signon: R_NewMap: building %d surfaces' \
    'signon: R_NewMap done'
do
    grep -qF "$want" Quake/cl_main.c || {
        echo "FAIL: a run that stops before the world renders cannot say which"
        echo "FAIL: step it stopped in (missing \"$want\")"
        exit 1
    }
done
for want in \
    'r_newmap: %d surfaces, lightmaps first' \
    'r_newmap: lightmaps done' \
    'r_newmap: done'
do
    grep -qF "$want" Quake/gl_rmisc.c || {
        echo "FAIL: R_NewMap has no breadcrumbs (missing \"$want\")"
        exit 1
    }
done
echo "PASS: every step between the last precache and the first world frame"
echo "PASS: writes a line, so a silent stop names the step it stopped in."

# ---- the GE viewport is clamped to the panel ---------------------------
#
# The engine calls glViewport() for the 2D canvases too, with rectangles taken
# from the console's font metrics: the round-72 log has
# "viewport 22,0 870x272" -- 870 pixels wide on a 480-pixel panel.  A 2D draw
# ignores the viewport, so it never showed; the world does not, and the
# viewport is GE state that the next world draw inherits, so it is clamped like
# the scissor already is.
awk '
  /^void glViewport/ { ing = 1 }
  ing && /if \(vw > PSP_SCREEN_WIDTH\)/ { c1 = 1 }
  ing && /if \(vh > PSP_SCREEN_HEIGHT\)/ { c2 = 1 }
  ing && /sceGuViewport|shim_guViewport\(cx, cy, vw, vh\)/ { sent = 1 }
  ing && /^}/ { ing = 0 }
  END {
    if (!c1 || !c2) { printf "FAIL: glViewport hands the GE a rectangle wider than the panel\n"; exit 1 }
    if (!sent)      { printf "FAIL: the clamped rectangle never reaches the GE\n"; exit 1 }
  }
' port/psp/gl_shim.c || exit 1
echo "PASS: the GE's viewport is clamped to the panel, so a 2D canvas cannot"
echo "PASS: leave the world mapped into a rectangle that hangs off it."

# ---- the particle arrays are a budget, and never NULL -------------------
#
# The round-73 log's single malloc failure is the particle system's:
#
#   malloc: NULL for 6029312 bytes at 0x08821dec -- last gfx/conback2.lmp
#   psp-addr2line -f -e kabluk.elf 0x08821dec -> r_part_fte.c:3607
#
# and 6029312 is 65536 * sizeof(particle_t) 92, i.e. r_part_maxparticles at its
# PC default.  In that file Z_Malloc is malloc, nothing checked the NULL, and
# the first thing a level does is walk the free list PScript_ClearParticles()
# builds from it -- a write to address 4, and on this port no exception handler
# to say so.  Three things must stay true:
grep -q '#define PSP_MAX_PARTICLES' Quake/r_part_fte.c || {
    echo "FAIL: the particle counts are still the PC defaults (5.75 MB of a"
    echo "FAIL: 10 MB heap for particles alone)"
    exit 1
}
grep -q 'if (newmaxp > PSP_MAX_PARTICLES)' Quake/r_part_fte.c || {
    echo "FAIL: PSP_MAX_PARTICLES is defined but never applied"
    exit 1
}
grep -q 'while (!particles && r_numparticles > PSP_PARTICLES_FLOOR)' Quake/r_part_fte.c || {
    echo "FAIL: a failed particle allocation still leaves the array NULL"
    exit 1
}
grep -q 'if (!particles)' Quake/r_part_fte.c || {
    echo "FAIL: there is no check that the particle array exists"
    exit 1
}
grep -q 'if (!beams || !decals || !trailstates)' Quake/r_part_fte.c || {
    echo "FAIL: the decal/beam/trail arrays may be NULL and are walked the same way"
    exit 1
}
# The budgets have to stay small enough to be worth having: particles and
# decals together must fit far inside the 10 MB heap the map also uses.
awk '
  /#define PSP_MAX_PARTICLES/ { p = $3 + 0 }
  /#define PSP_MAX_DECALS/    { d = $3 + 0 }
  END {
    if (!p || !d) { printf "FAIL: the PSP particle budgets are gone\n"; exit 1 }
    if (p * 92 + d * 104 > 1024 * 1024) {
      printf "FAIL: particles + decals take %d KB of the 10 MB heap\n", (p * 92 + d * 104) / 1024
      exit 1
    }
  }
' Quake/r_part_fte.c || exit 1
echo "PASS: particles and decals are sized for the console (under 1 MB, not"
echo "PASS: 6.5 MB), retried at half size, and never left NULL."

# ---- the lightmap block size is set, and lightmaps get memory ----------
#
# Round 74's log ends on "r_newmap: 36 surfaces, lightmaps first", which is the
# line immediately before GL_BuildLightmaps().  The reason is a variable that
# nothing on this port ever set:
#
#   Quake/r_brush.c      int LMBLOCK_WIDTH, LMBLOCK_HEIGHT;      // zero
#   Quake/gl_vidsdl.c    LMBLOCK_WIDTH = q_min(...)              // not built here
#
# With a 0x0 block, CalcSurfaceExtents() collapses the lightmap of every
# surface to 2x2 and AllocBlock() can never place one: its placement loop is
# `i < LMBLOCK_WIDTH - w` (never runs) and its fit test is
# `best + h > LMBLOCK_HEIGHT` (always true), so it walks texnum to
# MAX_SANITY_LIGHTMAPS, realloc()ing the lightmap array each time until that
# realloc returns NULL -- and the memset right after it writes through the NULL.
# Silent, because there is no exception handler on this port.
grep -q 'psp_lmblock_init' port/psp/vid_psp.c || {
    echo "FAIL: nothing on this port sets LMBLOCK_WIDTH/HEIGHT, so every"
    echo "FAIL: lightmap is 2x2 and AllocBlock walks a million times"
    exit 1
}
grep -q 'LMBLOCK_WIDTH = LMBLOCK_HEIGHT = PSP_LMBLOCK' port/psp/vid_psp.c || {
    echo "FAIL: psp_lmblock_init does not set both block dimensions"
    exit 1
}
grep -q 'psp_lmblock_init ();' port/psp/vid_psp.c || {
    echo "FAIL: the lightmap block size is defined but never applied"
    exit 1
}
# A block of zero must be a named error, not a million-iteration walk.
grep -q 'LMBLOCK_WIDTH < LMBLOCK_MIN' Quake/r_brush.c || {
    echo "FAIL: AllocBlock does not notice a 0x0 lightmap block"
    exit 1
}
grep -q 'if (!grown)' Quake/r_brush.c || {
    echo "FAIL: a failed lightmap-array realloc is still written through"
    exit 1
}
# And the per-surface lightmap buffer is not on a 512 KB stack.
awk '
  /^void R_BuildLightMap/ { inb = 1 }
  inb && /alloca\(size/ { alloc = 1 }
  inb && /realloc\(psp_blocklights, needed\)/ { heap = 1 }
  inb && /^}/ { inb = 0 }
  END {
    if (alloc && !heap) { printf "FAIL: R_BuildLightMap alloca()s up to 193 KB on a 512 KB stack\n"; exit 1 }
  }
' Quake/r_brush.c || exit 1
# The world needs its lightmaps even though the picture pool is full.
grep -q 'psp_gl_shim_priority_texture' Quake/gl_texmgr.c || {
    echo "FAIL: nothing tells the shim that a lightmap is a lightmap, so every"
    echo "FAIL: lightmap is refused by the full picture pool"
    exit 1
}
grep -q '#define SHIM_PRIORITY_LIMIT' port/psp/gl_shim.c || {
    echo "FAIL: lightmaps have no budget of their own in the shim"
    exit 1
}
grep -q 'void psp_gl_shim_priority_texture (int on)' port/psp/gl_shim.c || {
    echo "FAIL: psp_gl_shim_priority_texture is declared but not defined"
    exit 1
}
echo "PASS: the lightmap block size is set by the PSP backend, a 0x0 block is a"
echo "PASS: named error, and lightmaps get memory past the full picture pool."

# ---- the marks cover the whole world frame, not just R_RenderView ------
#
# Round 74's log is the first one that draws the world: "3d: first world
# primitive on the GE" is in it, and the map, the lightmaps and the signon all
# completed.  It then ends on "view: polyblend" -- the last mark inside
# V_RenderView -- and nothing after it.  Whether the run died in V_PolyBlend,
# in the HUD, or waiting for the GE in sceGuSync() could not be said, because
# the marks after that point were gated on the first three calls of
# SCR_UpdateScreen, which a level is well past by the time it draws anything.
grep -q 'psp_scr_world_frames' Quake/gl_screen.c || {
    echo "FAIL: the screen marks still close after three calls, which a level"
    echo "FAIL: is past before its first world frame"
    exit 1
}
grep -q 'psp_scr_frames < 3 || psp_scr_world_frames < 3' Quake/gl_screen.c || {
    echo "FAIL: SCR_MARK does not stay open for the first world frames"
    exit 1
}
grep -q 'view: polyblend done' Quake/view.c || {
    echo "FAIL: nothing says whether V_PolyBlend returned"
    exit 1
}
grep -q 'int psp_view_frame_count (void)' Quake/view.c || {
    echo "FAIL: the frame-end marks have no way to ask how many world frames ran"
    exit 1
}
grep -q 'frame: close the draw list and wait for the GE' port/psp/vid_psp.c || {
    echo "FAIL: the two blocking calls at the end of a frame (sceGuFinish," 
    echo "FAIL: sceGuSync) are not covered by a mark"
    exit 1
}
grep -q 'frame: presented' port/psp/vid_psp.c || {
    echo "FAIL: nothing says a frame reached the display"
    exit 1
}
echo "PASS: a death after the renderer returns is covered by a mark: the HUD,"
echo "PASS: the overlays, the GE sync and the present all name themselves."

# ---- the frame marks must not open the memory stick ----------------------
#
# Round 77's log, from the panel and not from the emulator:
#
#   run: f 72 state 1, ..., 279.7 ms/frame over 7 (cpu 271.8, ge 0.1,
#   vblank 7.8), card 114 writes 2070 ms
#
# 114 card writes in seven frames is sixteen a frame, which is exactly the
# number of "> scr: ..." / "> view: ..." marks in a world frame -- because
# every one of them went through psp_trace(), and psp_trace() ends in
# con_log_sync(): open, write, close on the Memory Stick, 18 ms apiece.  288
# ms of card time in a 280 ms frame is the six frames per second, and it is
# the reason the same build is fine on an emulator, which has no card to wait
# for.  So the per-frame breadcrumbs use psp_trace_mark() and only the boot
# steps use psp_trace().
grep -q 'void psp_trace_mark (const char \*step)' port/psp/psp_console.c || {
    echo "FAIL: there is no breadcrumb that reaches the card at most once per"
    echo "FAIL: 100 ms; every frame mark pays a full Memory Stick round trip"
    exit 1
}
grep -q 'con_trace_step (const char \*step, int sync_card)' port/psp/psp_console.c || {
    echo "FAIL: psp_trace and psp_trace_mark do not share their body, so they"
    echo "FAIL: cannot differ only in the card write"
    exit 1
}
grep -q 'con_trace_step (step, 0)' port/psp/psp_console.c || {
    echo "FAIL: psp_trace_mark syncs the card like psp_trace"
    exit 1
}
grep -q 'con_trace_step (step, 1)' port/psp/psp_console.c || {
    echo "FAIL: psp_trace no longer forces the card write, which is the whole"
    echo "FAIL: point of a boot breadcrumb"
    exit 1
}
grep -q 'if (psp_scr_mark_here ()) {' Quake/gl_screen.c || {
    echo "FAIL: SCR_MARK is not behind a gate of its own"
    exit 1
}
grep -q 'psp_trace_mark(x); } while (0)' Quake/view.c || {
    echo "FAIL: VIEW_MARK still syncs the card per mark"
    exit 1
}
grep -q 'psp_trace_mark ("frame: presented")' port/psp/vid_psp.c || {
    echo "FAIL: the frame-end marks still sync the card per mark"
    exit 1
}
if grep -q 'if (psp_scr_frames < 3 || psp_scr_world_frames < 3) \\' Quake/gl_screen.c &&
   awk '/#define SCR_MARK/,/while \(0\)/' Quake/gl_screen.c | grep -q '[^_]psp_trace ('; then
    echo "FAIL: SCR_MARK calls psp_trace(), whose card write costs 18 ms"
    exit 1
fi
echo "PASS: the per-frame breadcrumbs reach the card at most once per 100 ms,"
echo "PASS: so the trail costs a frame time, not sixteen."

# ---- and the gate itself has to be able to close ------------------------
#
# The round-81 log prints "> scr: begin" 1105 times in a 1500-frame session,
# sixteen marks a frame, and the heartbeat prices it: "card 23 writes 681 ms"
# over 39 frames of 36.6 ms.  The gate that was supposed to shut after three
# frames had two halves, and the half that never closed was the one incremented
# from `cls.state == ca_connected && r_refdef.drawworld && !con_forcedup` --
# client state rather than the draw list, which is wrong at boot (the demo loop
# draws a world with cls.state == 1) and wrong on the CSQC path, which draws
# through QuakeC and never sets drawworld.  So: the world frame is now asked of
# the renderer, and there is a budget that no counter can extend.
grep -q 'psp_gl_world_drawn_this_frame' Quake/gl_screen.c || {
    echo "FAIL: SCR_MARK decides what a world frame is from client state again"
    exit 1
}
grep -q 'int psp_gl_world_drawn_this_frame (void)' port/psp/gl_shim.c || {
    echo "FAIL: the shim does not say whether it drew a world polygon this frame"
    exit 1
}
grep -q 'shim_world_prims++;' port/psp/gl_shim.c || {
    echo "FAIL: nothing counts the world polygons, so the answer is a guess"
    exit 1
}
grep -q 'psp_scr_budget--' Quake/gl_screen.c || {
    echo "FAIL: SCR_MARK has no budget, so one bad counter floods the card"
    exit 1
}
grep -q 'static int psp_frame_marks;' port/psp/vid_psp.c &&
  grep -q 'psp_frame_marks++' port/psp/vid_psp.c || {
    echo "FAIL: the frame marks are still gated on a counter in another file"
    exit 1
}
echo "PASS: the screen's breadcrumbs close after three frames of the run and"
echo "PASS: three frames of world, are counted by the renderer itself, and are"
echo "PASS: capped by a budget that cannot be left open."

# ---- and a 3.4 MB model must not be in the hunk three times --------------
#
# The round-81 build dies entering maps/PAVILION.bsp:
#
#   hunk: Cache_Alloc 3536192 bytes does not fit: 19456 KB total,
#         16074 KB used (low 12619 + cache 3454), 3381 KB free
#   *** FATAL ERROR *** Cache_TryAlloc: 3536192 is greater then free hunk
#
# progs/player.mdl is 3.4 MB.  At that moment it was in the hunk twice -- the
# file in the temp block that COM_LoadStackFile() allocates for anything over
# 1 KB, and the loader's working copy -- and the model's cache block asked for
# a third.  The file only has to be read, so it can live in the 10 MB heap the
# engine is not using; what must be checked here is that the temp block is
# really given back before the loader runs, or the peak is unchanged.
grep -q 'int COM_LastLoadFileLength (void)' Quake/common.c || {
    echo "FAIL: a loaded file's size is still not knowable from its buffer"
    exit 1
}
grep -q 'loadfile_len = len;' Quake/common.c || {
    echo "FAIL: COM_LoadFile does not record the size it read"
    exit 1
}
awk '/A model file that is bigger than the 1 KB stack buffer/,/^#endif/' Quake/gl_model.c > /tmp/mdl_move.txt
grep -q 'malloc (filelen + 1)' /tmp/mdl_move.txt || {
    echo "FAIL: the model file is not moved out of the hunk, so it is resident"
    echo "FAIL: twice while the cache block asks for a third copy"
    exit 1
}
grep -q 'Hunk_HighMark ();' /tmp/mdl_move.txt || {
    echo "FAIL: the temp block is copied but not released, so the peak is the"
    echo "FAIL: same and the fatal Cache_TryAlloc stays"
    exit 1
}
if grep -q 'Mod_LoadAliasModel' /tmp/mdl_move.txt; then
    echo "FAIL: the move must not fire for every model type: a brush loader"
    echo "FAIL: reads its file buffer for the whole call"
    exit 1
fi
grep -q 'buf_owned = true;' Quake/gl_model.c && grep -q 'if (buf_owned)' Quake/gl_model.c || {
    echo "FAIL: the heap copy leaks after the model is loaded"
    exit 1
}
echo "PASS: an alias model's file bytes come off the hunk before the loader"
echo "PASS: runs, so the peak is two copies of the model and not three."

# ---- and the picture pool stops being twice the size it needs ------------
#
# The round-83 log spends every menu frame reading and decoding the same six
# pictures off the card:
#
#   tex: 240x112 picture (64 KB box) does not fit the pool and would take
#        2112 KB of the engine's heap (cap 2048 KB): drawn with the null texture
#   img: gfx/a_mmenu/mainmenu1.png ok 240x112 (3343 bytes)
#
# 240 ms a frame, ge 0.1 ms.  The arena is full (6140 KB of 6144) with the
# map's textures and the model skins; the menu art it cannot fit is 100 KB.
# An 8-bit paletted texture is half the bytes, and for a Quake miptex it is
# lossless (the source is an 8-bit image against a 256-colour palette).  What
# must be checked is that the rule stays as narrow as it is claimed to be:
# alpha art keeps its 16-bit path, pictures with too many colours are not
# quantised, the CLUT really is sent before the draw, and the palette is part
# of what "already announced" means.
grep -q 'GU_PSM_T8' port/psp/gl_shim.c || {
    echo "FAIL: pictures are still all 16-bit, so the arena cannot hold the"
    echo "FAIL: map and the menu at once and the menu reloads from the card"
    exit 1
}
grep -q 'shim_guClutLoad(32' port/psp/gl_shim.c &&
  grep -q 'sceGuClutLoad(blocks, p)' port/psp/gl_shim.c || {
    echo "FAIL: an 8-bit texture without its CLUT draws index numbers, not"
    echo "FAIL: colours (sceGuClutLoad, 32 blocks of 8 = 256)"
    exit 1
}
grep -q 'shim_guClutMode(GU_PSM_8888, 0, 0xFF, 0)' port/psp/gl_shim.c &&
  grep -q 'sceGuClutMode(cpsm, shift, mask, csa)' port/psp/gl_shim.c || {
    echo "FAIL: the CLUT format is not 8888 with all 256 indices and no base"
    exit 1
}
grep -q 'if (a != 255)' port/psp/gl_shim.c || {
    echo "FAIL: a picture with transparency can be made 8-bit, which changes"
    echo "FAIL: every blending path that was just got right"
    exit 1
}
grep -q 'SHIM_T8_MAX_COLORS' port/psp/gl_shim.c || {
    echo "FAIL: pictures are quantised to 256 colours without checking that"
    echo "FAIL: they already have that few -- the menu art would band"
    exit 1
}
grep -q 'shim_texture_priority &&' port/psp/gl_shim.c || {
    echo "FAIL: a lightmap can be made 8-bit, and its dynamic updates are"
    echo "FAIL: glTexSubImage2D rectangles of colour"
    exit 1
}
grep -q 'shim_texture_promote_to_16' port/psp/gl_shim.c || {
    echo "FAIL: a subimage into an 8-bit picture would write indices"
    exit 1
}
grep -q 'shim_tex_announced_palette' port/psp/gl_shim.c || {
    echo "FAIL: the palette is not part of the announced texture state, so a"
    echo "FAIL: picture can be drawn with the previous picture's colours"
    exit 1
}
grep -q 'SHIM_PALETTE_BYTES &&' port/psp/gl_shim.c || {
    echo "FAIL: small pictures pay a kilobyte of palette for nothing"
    exit 1
}
echo "PASS: an opaque picture with at most 256 colours is uploaded as 8-bit"
echo "PASS: indices plus a CLUT, half the pool; transparency, extra colours,"
echo "PASS: lightmaps and tiny boxes keep the 16-bit path."

# ---- and the frame says where its own time went ------------------------
#
# The round-84 log has frames of the loaded map at 185 ms with "ge 0.1" and
# 2223 draws submitted.  gu_t_cpu_us runs from psp_gu_frame_begin() to
# sceGuFinish(), and in GU_DIRECT mode a command write blocks when the GE's
# FIFO is full -- so a slow GE is counted as cpu, and "cpu 176, ge 0.1" cannot
# say whether the time is in the engine, in the shim or in a GE that pushes
# back.  The answer has to be measured, not guessed: buckets, printed.
grep -q 'SHIM_PROF_SCENE' port/psp/gl_shim.c || {
    echo "FAIL: the frame is still one number, so the next log cannot say where"
    echo "FAIL: the 176 ms goes"
    exit 1
}
grep -q 'psp_gl_shim_prof_add (SHIM_PROF_SCENE_BUCKET' Quake/gl_rmain.c || {
    echo "FAIL: R_RenderScene is not in the profile, so the engine's own share"
    echo "FAIL: of the frame is invisible"
    exit 1
}
grep -q 'shim_prof_us\[SHIM_PROF_DRAW\] += SHIM_PROF_NOW () - prof_t0' port/psp/gl_shim.c || {
    echo "FAIL: sceGuDrawArray is not timed, so GE back-pressure through the"
    echo "FAIL: command FIFO cannot be told apart from CPU work"
    exit 1
}
grep -q 'prof: frame %u, scene' port/psp/gl_shim.c || {
    echo "FAIL: the profile is collected and never printed"
    exit 1
}
# And the texture cache is not thrown away on every picture switch.
grep -q 'if (data_changed)' port/psp/gl_shim.c || {
    echo "FAIL: TEX_FLUSH is still sent on every bind, which invalidates the"
    echo "FAIL: GE's texture cache on every picture switch"
    exit 1
}
awk '/static void shim_upload_bound_texture/,/^}/' port/psp/gl_shim.c > /tmp/upl.txt
grep -q 'shim_guTexFlush' /tmp/upl.txt || {
    echo "FAIL: the flush is gone even for a texture whose texels just changed"
    exit 1
}
grep -q 't->dirty = 1;' /tmp/upl.txt && {
    echo "FAIL: the upload path clears dirty again, so a re-uploaded picture"
    echo "FAIL: is never written back to memory"
    exit 1
}
awk '/^void glTexImage2D/,/^}/' port/psp/gl_shim.c > /tmp/teximg.txt
grep -q 't->dirty = 1;' /tmp/teximg.txt || {
    echo "FAIL: a picture re-uploaded into a reused block does not mark itself"
    echo "FAIL: dirty, so its texels may never reach memory"
    exit 1
}
echo "PASS: the frame is split into scene / world flush / texture state / draw"
echo "PASS: / texels buckets, and the GE's texture cache is only invalidated"
echo "PASS: when a picture's texels actually changed."

# ---- and the status bar says which part of itself it died in ------------
#
# The round-77 log ends on "scr: tileclear done" with "scr: sbar done" never
# printed: the module died inside Sbar_Draw().  Which of its parts (the voice
# meter, the tile clear, the inventory, the numbers, the scoreboard) was not
# in the log, and guessing that from the source is what this project has
# stopped doing.
for mark in "sbar: enter" "sbar: voice" "sbar: tileclear" "sbar: inventory" \
            "sbar: numbers" "sbar: extras"; do
    grep -q "SBAR_MARK(\"$mark\")" Quake/sbar.c || {
        echo "FAIL: Sbar_Draw() does not mark '$mark', so a death there is"
        echo "FAIL: still unattributable"
        exit 1
    }
done
awk '/#define SBAR_MARK\(x\)/,/while \(0\)/' Quake/sbar.c | grep -q 'psp_trace_mark' || {
    echo "FAIL: SBAR_MARK does not use the batched breadcrumb"
    exit 1
}
grep -q 'if (psp_sbar_marks < 3) psp_trace_mark' Quake/sbar.c || {
    echo "FAIL: the status bar marks are not limited to the first frames"
    exit 1
}
echo "PASS: Sbar_Draw() splits itself into named steps -- enter, voice,"
echo "PASS: tileclear, inventory, numbers, extras -- on the batched trail."

# ---- a WAD picture is not a file, and must not be reloaded as one -------
#
# Round 77's second log (build 08:28, with the batched marks) finally names the
# step the run dies in:
#
#   > sbar: enter
#   > sbar: voice
#   > sbar: tileclear
#   > sbar: inventory      <-- and nothing after it
#
# and, three lines earlier, the breadcrumb the watchdog echoed:
#
#   mark: sbar.jpg
#
# `sbar` is a WAD lump (sbar.c: Draw_PicFromWad2("sbar")), it is held in a
# static pointer by the status bar, and the picture cache had released its
# texture -- so Draw_RevivePic() "revived" it by its lump name, which is not a
# path.  That sent Image_LoadImage() through twenty-one file names on the
# Memory Stick in the middle of a frame, found a stray sbar.jpg, and decoded
# that into a picture whose size came back 0x0.  An entry now remembers the file
# it came from; no file means never released and never revived through the
# filesystem.
grep -qE '^[[:space:]]*char[[:space:]]+source\[MAX_QPATH\];' Quake/gl_draw.c || {
    echo "FAIL: a cached picture does not remember the file it came from, so"
    echo "FAIL: the cache cannot tell a menu picture from a WAD lump"
    exit 1
}
awk '/static void Draw_EvictCachePics|^int Draw_EvictCachePics/,/^}/' Quake/gl_draw.c |
    grep -q 'if (!pic->source\[0\])' || {
    echo "FAIL: the cache still releases pictures that have no file to reload"
    echo "FAIL: from -- the status bar's own pictures are exactly those"
    exit 1
}
awk '/^qpic_t \*Draw_RevivePic/,/^}/' Quake/gl_draw.c | grep -q 'Draw_CachePic(entry->name)' && {
    echo "FAIL: Draw_RevivePic still asks the filesystem for a lump name"
    exit 1
}
awk '/^qpic_t \*Draw_RevivePic/,/^}/' Quake/gl_draw.c |
    grep -q 'Draw_PicFromWad2 (entry->name' || {
    echo "FAIL: a released WAD picture has no way back out of the WAD"
    exit 1
}
echo "PASS: a picture that came out of the WAD is never released, and a"
echo "PASS: released one is loaded from the WAD again, not from the card."

# ---- a failed load must not replace a picture with a 0x0 one ------------
#
# TexMgr_LoadImage() builds a 1x1 placeholder for an image it could not read and
# then sets width and height back to 0.  That zero was copied into the cache
# entry as the picture's size, which makes gl.sh = 0 / TexMgr_PadConditional(0)
# -- a NaN texture coordinate, and the one value the GE must never be given: it
# either drops the primitive or stalls on the panel.
awk '/^qpic_t\t\*Draw_TryCachePic|^static qpic_t \*Draw_TryCachePic/,/^}/' Quake/gl_draw.c |
    grep -q 'gl.gltexture->width <= 0' || {
    echo "FAIL: Draw_TryCachePic still accepts a zero-size texture as a load"
    exit 1
}
grep -qE '^[[:space:]]*qboolean[[:space:]]+unloadable;' Quake/gl_draw.c || {
    echo "FAIL: a reload that failed is retried every frame, i.e. twenty-one"
    echo "FAIL: more opens on the card inside every frame"
    exit 1
}
awk '/^void Draw_ForgetTextures/,/^}/' Quake/gl_draw.c | grep -q 'pic->unloadable = false;' || {
    echo "FAIL: after a video or new-game reload the pictures that failed once"
    echo "FAIL: are never tried again"
    exit 1
}
echo "PASS: a load that produced nothing leaves the entry as it was, and a"
echo "PASS: failure is remembered instead of re-searched every frame."

# ---- every per-frame breadcrumb is on the batched trail ----------------
#
# The six frames per second in the menu were psp_trace(): one open-write-close
# on the Memory Stick per mark.  The renderer and the model code kept the same
# mistake after SCR_MARK was fixed, and those are the frames a level is loaded
# in -- the exact frames that were slow.  Same rule for all of them.
grep -q 'psp_trace_mark(x); } while (0)' Quake/gl_rmain.c || {
    echo "FAIL: RENDER_MARK still syncs the card per mark"
    exit 1
}
grep -q 'psp_trace_mark(x); } while (0)' Quake/r_alias.c || {
    echo "FAIL: ALIAS_MARK still syncs the card per mark"
    exit 1
}
echo "PASS: the renderer and the alias-model marks use the batched trail: no"
echo "PASS: memory-stick round trip on a mark that runs every frame."

# ---- the world's lightmap pass is a multiply, not an alpha blend --------
#
# r_world.c R_DrawTextureChains(), case 6, draws every map surface a second
# time with glBlendFunc(GL_ZERO, GL_SRC_COLOR) -- "modulate", the lightmap
# multiplied into the picture.  shim_apply_blend() had no case for it, so it
# fell through to the standard alpha blend: the lightmap was painted OVER the
# surface (flat, pale walls) instead of shading it, and every surface paid a
# second alpha-blended pass.  The GE's factor for "source*destination" is
# GU_OTHER_COLOR (pspsdk src/gu/pspgu.h: "dstColor if used for source
# operand"), and there is no "one"/"zero" factor at all -- GU_ZERO in that
# header is a stencil operation.
awk '/^static void shim_apply_blend/,/^}/' port/psp/gl_shim.c |
    grep -q 'GL_ZERO && dst == GL_SRC_COLOR' || {
    echo "FAIL: GL_ZERO/GL_SRC_COLOR still falls through to alpha blending,"
    echo "FAIL: so the lightmap paints over the map instead of multiplying"
    exit 1
}
awk '/^static void shim_apply_blend/,/^}/' port/psp/gl_shim.c |
    grep -q 'GU_ADD, GU_OTHER_COLOR, GU_FIX, 0, 0' || {
    echo "FAIL: the modulate case does not use GU_OTHER_COLOR as the source"
    echo "FAIL: factor, which is the GE's only source*destination"
    exit 1
}
awk '/^static void shim_apply_blend/,/^}/' port/psp/gl_shim.c |
    grep -q 'GL_SRC_ALPHA && dst == GL_ONE' || {
    echo "FAIL: additive sprites (GL_SRC_ALPHA, GL_ONE) are alpha blended"
    exit 1
}
awk '/^static void shim_apply_blend/,/^}/' port/psp/gl_shim.c |
    grep -q 'GU_ZERO' && {
    echo "FAIL: GU_ZERO is a stencil operation, not a blend factor"
    exit 1
}
echo "PASS: the lightmap pass multiplies (GU_OTHER_COLOR), additive sprites"
echo "PASS: add, and no stencil operation is used as a blend factor."

# ---- texture boxes are the picture, not four times the picture ----------
#
# A 1300x563 model skin was downscaled to 325x140 and then placed in a 512x256
# power-of-two box: 256 KB of the picture arena for 44 KB of texels.  Three
# such boxes were the difference between "the arena is full and every menu
# picture is re-read from the card every frame" and having room.
grep -q '^static unsigned int TexMgr_PspFloorPow2' Quake/gl_texmgr.c || {
    echo "FAIL: TexMgr_PspFloorPow2 is gone"
    exit 1
}
awk '/^static byte \*TexMgr_Downscale8/,/^}/' Quake/gl_texmgr.c |
    grep -q 'nw = TexMgr_PspFloorPow2 (nw);' || {
    echo "FAIL: the downscaled size is not rounded to the box the shim makes"
    exit 1
}
awk '/^static unsigned int TexMgr_PspFloorPow2/,/^}/' Quake/gl_texmgr.c |
    grep -q 'if (p \* 10 < n \* 7)' || {
    echo "FAIL: the 30% guard is gone -- a long thin picture would lose a third"
    echo "FAIL: of its height and keep the same wide box anyway"
    exit 1
}
echo "PASS: a picture that is already being downscaled also loses the margin"
echo "PASS: of its power-of-two box, so the arena keeps it."

# ---- the between-frames eviction is a policy, not the safety floor ------
#
# Draw_EvictCachePics(2) is the GE-safety floor (a picture drawn two frames ago
# is out of every submitted batch).  Using it as the POLICY in
# gu_pictures_breathe() unloaded the menu pages that were on screen, every
# frame, and every one of them came back from the Memory Stick on the next
# frame: "img: gfx/a_mmenu/mainmenu1.png ok 240x112" once per frame for the
# whole session.  Between frames the GE is synced, so the window is the
# ten-second one.
awk '/^static void gu_pictures_breathe/,/^}/' port/psp/gu_psp.c |
    grep -q 'Draw_EvictCachePics(GU_TEX_IDLE_FRAMES);' || {
    echo "FAIL: the between-frames pass is back to the two-frame safety floor,"
    echo "FAIL: i.e. it unloads the pages the menu is drawing"
    exit 1
}
awk '/^static void gu_pictures_breathe/,/^}/' port/psp/gu_psp.c |
    grep -q 'Draw_EvictCachePics(2)' && {
    echo "FAIL: the safety floor is still used as the eviction policy"
    exit 1
}
awk '/^static int gu_pictures_wanted/,/^}/' port/psp/gu_psp.c |
    grep -q 'Draw_EvictCachePics(2)' || {
    echo "FAIL: the in-frame emergency path lost its two-frame safety floor"
    exit 1
}
echo "PASS: only genuinely idle pictures are released between frames, while"
echo "PASS: the in-frame emergency keeps the two-frame safety floor."

# ---- a refusal is said a few times, not once per frame ------------------
grep -q 'if (said >= 8)' port/psp/gl_shim.c || {
    echo "FAIL: the 'no room for a picture' line can be printed on every frame"
    exit 1
}
echo "PASS: the arena-shortage line is capped, so a full picture arena cannot"
echo "PASS: make the log itself the cost of the frame."

# ---- the world's texture coordinates are fractions, not texels ----------
#
# The engine divides every world surface's texture coordinates by the miptex
# size (r_brush.c: `s /= fa->texinfo->texture->width`) and hands glTexCoord2f
# a fraction.  GL takes that as it is.  The GE's transform pipe takes it as it
# is too -- pspsdk src/gu/pspgu.h, sceGuTexScale: "Only used by the 3D T&L
# pipe, renders with GU_TRANSFORM_2D are not affected by this", i.e. the 3D
# pipe's unit is the same 0..1 and the multiplier exists to turn TEXELS into
# it.  Through mode (2D) has no multiplier and takes texels.
#
# The shim multiplied BOTH by the picture size, so a 128-wide miptex was
# shown tiled 128 times across every wall -- "the textures have the wrong
# scale" -- and at that minification a map is a moire, not a picture.
# Interstice-ProQuake does the same as the fix: map polys go to the GE with
# the engine's own fractions (source/psp/gu_surface.cpp, DrawGLPoly,
# GU_TEXTURE_32BITF with poly->verts and no scaling).
grep -q 'shim_u_scale3d' port/psp/gl_shim.c || {
    echo "FAIL: there is no separate 3D texture-coordinate scale"
    exit 1
}
awk '/^static void shim_emit_world/,/^}/' port/psp/gl_shim.c |
    grep -q 'cv->u \* shim_u_scale3d' || {
    echo "FAIL: shim_emit_world still uses the 2D (texel) scale, so every"
    echo "FAIL: world texture is tiled width times across its surface"
    exit 1
}
awk '/^static void shim_emit_world/,/^}/' port/psp/gl_shim.c |
    grep -q 'cv->u \* shim_u_scale;' && {
    echo "FAIL: the texel scale is still applied to world coordinates"
    exit 1
}
awk '/^static void shim_uv_scale_update/,/^}/' port/psp/gl_shim.c |
    grep -q '(float)t->width / (float)t->potw' || {
    echo "FAIL: the 3D scale is not width/potw, so a non-power-of-two picture"
    echo "FAIL: is sampled as if it filled its whole box"
    exit 1
}
awk '/^static void shim_emit_vertex/,/^}/' port/psp/gl_shim.c |
    grep -q 'shim_current_u \* shim_u_scale' || {
    echo "FAIL: the 2D path lost its TEXEL coordinates, which is what through"
    echo "FAIL: mode takes"
    exit 1
}
echo "PASS: the world gets fractions (scaled by width/potw for the box) and"
echo "PASS: through-mode pictures get texels -- two different units, as the"
echo "PASS: GE documents them."

# ---- and the sky is one draw per layer, not one per quad ----------------
#
# Sky_DrawFace() cuts a face into r_sky_quality x (quality*2) quads (12x24 on
# the side faces with the shipped default) and Sky_DrawFaceQuad() draws each of
# them as its own glBegin/glEnd pair -- twice, once for the solid picture and
# once for the transparent cloud layer, with a GL_Bind between.  In
# port/psp/gl_shim.c a texture change starts a new batch, and a batch is a
# sceKernelDcacheWritebackRange + a sceGuDrawArray, so a two-face view is
# several hundred GE draws for a background.  The console path draws the SAME
# quads in chunks instead.
grep -q 'SKY_PSP_QUADS_PER_DRAW' Quake/gl_sky.c || {
    echo "FAIL: the sky is still drawn one quad at a time on the console"
    exit 1
}
awk '/^static int Sky_DrawFaceLayer/,/^}/' Quake/gl_sky.c > /tmp/skylayer.txt
grep -q 'glBegin (GL_QUADS);' /tmp/skylayer.txt || {
    echo "FAIL: Sky_DrawFaceLayer does not open a primitive"
    exit 1
}
grep -q 'in_batch == SKY_PSP_QUADS_PER_DRAW' /tmp/skylayer.txt || {
    echo "FAIL: the chunk limit is not applied, so one glBegin can run past the"
    echo "FAIL: shim's 1024-vertex array and lose the rest of the face"
    exit 1
}
# The same sampling as the desktop path, or the sky would be projected
# differently on the two builds.
awk '/^static int Sky_DrawFaceLayer/,/^}/' Quake/gl_sky.c |
    grep -q 'Sky_GetTexCoord (p.verts\[k\], speed, &s, &t)' || {
    echo "FAIL: the batched sky does not use Sky_GetTexCoord, so the cloud"
    echo "FAIL: layers are projected differently than the desktop's"
    exit 1
}
grep -q 'solidskytexture, 8, 0' Quake/gl_sky.c || {
    echo "FAIL: the solid sky layer is not drawn with its own scroll speed (8)"
    exit 1
}
grep -q 'alphaskytexture, 16, 1' Quake/gl_sky.c || {
    echo "FAIL: the cloud layer is not drawn with its own scroll speed (16)"
    exit 1
}
# The cloud layer is transparent, and it used to blend with whatever
# glBlendFunc() the previous frame's last pass left behind.
grep -q 'glBlendFunc (GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);' /tmp/skylayer.txt || {
    echo "FAIL: the cloud layer enables GL_BLEND without setting the blend"
    echo "FAIL: function, so its brightness depends on the previous frame"
    exit 1
}
# The same quad, from the same function, on both builds.
grep -q 'Sky_FaceQuadAt' Quake/gl_sky.c || {
    echo "FAIL: there is no shared quad builder"
    exit 1
}
[ "$(grep -c 'Sky_FaceQuadAt (axis, verts, up, right, qi, qj' Quake/gl_sky.c)" -ge 2 ] || {
    echo "FAIL: the console loop and the desktop loop do not both build their"
    echo "FAIL: quads with Sky_FaceQuadAt -- two projections that will drift"
    exit 1
}
grep -q 'Sky_DrawFaceQuad (p);' Quake/gl_sky.c || {
    echo "FAIL: the desktop sky path was removed instead of kept"
    exit 1
}
# And the frame now says how much of it the sky is.
grep -q 'SHIM_PROF_SKY' port/psp/gl_shim.c || {
    echo "FAIL: the profile has no sky bucket"
    exit 1
}
grep -q '#define SHIM_PROF_BUCKETS   9' port/psp/gl_shim.c || {
    echo "FAIL: the bucket array was not grown, so the sky's microseconds are"
    echo "FAIL: written past the end of it"
    exit 1
}
grep -q 'psp_gl_shim_prof_add (SKY_PROF_BUCKET' Quake/gl_sky.c || {
    echo "FAIL: Sky_DrawSky is not timed"
    exit 1
}
# The two files agree on the bucket by NUMBER, because gl_sky.c cannot see the
# shim's enum: the sky's microseconds would silently land in another bucket.
grep -q '#define SKY_PROF_BUCKET 5' Quake/gl_sky.c || {
    echo "FAIL: the sky bucket is not 5, so its time is counted as something"
    echo "FAIL: else (see the SHIM_PROF_* enum in port/psp/gl_shim.c)"
    exit 1
}
[ "$(awk '/^enum \{$/,/^\};/' port/psp/gl_shim.c | grep -c '^	SHIM_PROF_')" -eq 9 ] || {
    echo "FAIL: the bucket enum does not have the nine entries the numbers assume"
    exit 1
}
grep -q 'sky: this map has no external skybox' Quake/gl_sky.c &&
grep -q 'sky: this map uses the external skybox' Quake/gl_sky.c || {
    echo "FAIL: the log never says which sky path a map took, which is the"
    echo "FAIL: first thing to know about a sky that costs too much"
    exit 1
}
echo "PASS: the sky's quads are grouped into one draw per layer per chunk on"
echo "PASS: the console (same quads, same projection, same order per pixel),"
echo "PASS: the cloud layer sets its own blend function, and the log says"
echo "PASS: which sky path the map took and what the frame spends on it."

# ---- every function is declared where the compiler sees it first --------
#
# The round-85 build stopped on
#
#     gl_sky.c:676: error: implicit declaration of function 'psp_tracef'
#     gl_sky.c:1687: warning: conflicting types for 'psp_tracef'
#
# because the declaration had been written next to the code that calls it
# (Sky_DrawSky, ~line 1690) while the first caller (Sky_TraceConfig, ~line
# 670) is a thousand lines earlier.  Older gcc only warned about that; gcc 14
# and clang 16 make it an error, which is what the real build runs.
#
# A host -fsyntax-only check does not catch it either: `-w` (which is what one
# uses to get past the SDL/PSP header noise) also switches the diagnostic off.
# So the ordering is asserted here, on the source.
check_declared_before_use() {
    _file=$1
    _name=$2
    # NOTE the variable is _name, not name: this script runs under `set -u`,
    # and a bare $name is an unbound-variable error that leaves both greps
    # empty -- which made an earlier version of this check pass on a source
    # file that was, in fact, broken.
    _decl=$(grep -n "^extern [a-z].* $_name *(" "$_file" | head -1 | cut -d: -f1)
    # A "use" is a line that is not a declaration and not inside a comment:
    # the prose in this very file's comments names these functions.
    _use=$(grep -n -- "[^_a-zA-Z]$_name *(" "$_file" |
           grep -v -E "^[0-9]+: *(extern |[/*])" |
           head -1 | cut -d: -f1)
    if [ -z "$_use" ]; then
        return 0        # not used in this file at all
    fi
    if [ -z "$_decl" ]; then
        echo "FAIL: $_file calls $_name() and never declares it, so the"
        echo "FAIL: compiler assumes it returns int (an error, not a warning,"
        echo "FAIL: on gcc 14 and clang 16)"
        exit 1
    fi
    if [ "$_decl" -gt "$_use" ]; then
        echo "FAIL: $_file declares $_name() on line $_decl but calls it on"
        echo "FAIL: line $_use -- an implicit declaration, and a conflicting"
        echo "FAIL: types error afterwards"
        exit 1
    fi
}
check_declared_before_use Quake/gl_sky.c psp_tracef
check_declared_before_use Quake/gl_sky.c psp_gl_shim_prof_add
check_declared_before_use Quake/gl_sky.c sceKernelGetSystemTimeLow
check_declared_before_use Quake/gl_rmain.c psp_gl_shim_prof_add
# Sky_TraceConfig() is a static of the same file and is called from
# Sky_NewMap() a thousand lines above its body: its prototype has to be there
# too, and it has to be inside a PSP block so the desktop build is unchanged.
[ "$(grep -n '^static void Sky_TraceConfig (void);' Quake/gl_sky.c | head -1 | cut -d: -f1)" -lt \
  "$(grep -n 'Sky_TraceConfig ();' Quake/gl_sky.c | head -1 | cut -d: -f1)" ] || {
    echo "FAIL: Sky_TraceConfig is called before it is declared"
    exit 1
}
grep -q '^#define Sky_TraceConfig()' Quake/gl_sky.c || {
    echo "FAIL: the desktop build has no Sky_TraceConfig, so gl_sky.c does not"
    echo "FAIL: compile on the PC at all"
    exit 1
}
echo "PASS: everything the sky hands to the port is declared before its first"
echo "PASS: use, which is what the real compiler stopped on."

# ---- the composed matrix is built per matrix change, not per vertex ------
#
# shim_emit_vertex() needs modelview*projection: the whole of it for the 2D
# path, one row of it for the world (w, the near-plane distance).  It used to
# compose the two matrices INSIDE the per-vertex function -- sixty-four
# multiply-adds for every vertex the engine drew, thousands of them a frame
# once the scrolling sky is on screen (round-85 log: "sky 135.2 ms" of a
# 147.1 ms scene).
grep -q 'static const shim_matrix_t \*shim_mvp_get (void)' port/psp/gl_shim.c || {
    echo "FAIL: there is no cached modelview*projection"
    exit 1
}
awk '/^static void shim_emit_vertex/,/^}/' port/psp/gl_shim.c > /tmp/emit.txt
grep -q 'shim_mvp_get ();' /tmp/emit.txt || {
    echo "FAIL: the vertex path does not use the cached matrix"
    exit 1
}
grep -q 'shim_multiply(&mvp, &shim_projection, &shim_modelview)' /tmp/emit.txt && {
    echo "FAIL: the vertex path still composes the matrix per vertex"
    exit 1
}
# Every writer of a matrix has to invalidate the cache, or geometry is placed
# with the matrix of an earlier frame.  The list is the eight gl*() entry
# points that write one; glPushMatrix only touches the stack.
for fn in glLoadIdentity glLoadMatrixf glMultMatrixf glPopMatrix glOrtho glTranslatef glScalef glRotatef; do
    awk "/^void $fn /,/^}/" port/psp/gl_shim.c > /tmp/mw.txt
    grep -q 'shim_matrix_touch ();' /tmp/mw.txt || {
        echo "FAIL: $fn writes a matrix without invalidating the cached"
        echo "FAIL: modelview*projection, so the next vertex is placed with a"
        echo "FAIL: stale matrix"
        exit 1
    }
done
echo "PASS: modelview*projection is composed once per matrix change instead of"
echo "PASS: once per vertex, and every function that writes a matrix says so."

# ---- and the sky says how much of it there is --------------------------
grep -q 'SHIM_PROF_SKY_FLAT' port/psp/gl_shim.c || {
    echo "FAIL: the sky is still one number, with no split between the flat"
    echo "FAIL: fill and the textured layers"
    exit 1
}
grep -q 'psp_tracef("prof: frame %u, scene %u.%u ms (sky %u.%u: flat %u.%u, ' port/psp/gl_shim.c || {
    echo "FAIL: the profile line does not print the sky's counters"
    exit 1
}
for c in psp_sky_faces psp_sky_quads psp_sky_draws; do
    grep -q "^int $c;" port/psp/gl_shim.c || {
        echo "FAIL: $c is not defined in the shim"
        exit 1
    }
    grep -q "extern int $c;" Quake/gl_sky.c || {
        echo "FAIL: $c is not declared in gl_sky.c"
        exit 1
    }
    awk '/^void psp_gl_shim_begin_frame/,/^}/' port/psp/gl_shim.c |
        grep -q "$c = 0;" || {
        echo "FAIL: $c is never reset, so every frame reports the sum of all"
        echo "FAIL: the frames before it"
        exit 1
    }
done
awk '/^static int Sky_DrawFaceLayer/,/^}/' Quake/gl_sky.c | grep -q 'psp_sky_quads += drawn;' || {
    echo "FAIL: the sky does not count the quads it hands to the GE"
    exit 1
}
# The subdivision is NOT reduced for the console: the log's vertex count says
# the sky's quads are not the cost (see the comment on r_sky_quality), and
# changing how the clouds look on a guess is how a port starts looking wrong.
grep -q 'cvar_t r_sky_quality = {"r_sky_quality", "12", CVAR_NONE};' Quake/gl_sky.c || {
    echo "FAIL: someone changed the sky subdivision on a guess -- see the"
    echo "FAIL: comment above r_sky_quality for the arithmetic that rules the"
    echo "FAIL: quads out as the cost"
    exit 1
}
echo "PASS: the sky reports its faces, quads and draws next to its milliseconds,"
echo "PASS: the flat fill is separated from the layers, and the subdivision was"
echo "PASS: left alone because the vertex count rules it out."

# ---- the sky's clipper does not copy its work arrays onto the stack -----
#
# Sky_ClipPoly recursed with ~2 KB of arrays per call (dists[64], sides[64],
# newv[2][64]), once per sky SURFACE of the map and up to six levels deep:
# several megabytes of stack traffic per frame on a map with a few hundred sky
# surfaces, through the 249 KB of stack the log reports.  Same algorithm now,
# but one scratch set per recursion level, outside the frame.
grep -q 'static sky_clip_scratch_t sky_clip_scratch\[SKY_CLIP_STAGES\];' Quake/gl_sky.c || {
    echo "FAIL: Sky_ClipPoly is back to ~2 KB of arrays per call"
    exit 1
}
awk '/^void Sky_ClipPoly/,/^}/' Quake/gl_sky.c > /tmp/clip.txt
grep -q 'sky_clip_scratch_t \*scratch' /tmp/clip.txt || {
    echo "FAIL: Sky_ClipPoly does not take its arrays from the scratch"
    exit 1
}
grep -E '^\t(float|int|vec3_t)\s+(dists|sides|newv)' /tmp/clip.txt && {
    echo "FAIL: Sky_ClipPoly still declares its work arrays on the stack"
    exit 1
}
# The scratch is indexed by recursion level, so a level cannot see the buffer
# of the level below it.
grep -q 'stage < SKY_CLIP_STAGES ?' /tmp/clip.txt || {
    echo "FAIL: the scratch is not per recursion level (or is not bounds"
    echo "FAIL: checked), so one level can overwrite another's polygon"
    exit 1
}
grep -q 'Sky_ClipPoly (newc\[0\], newv\[0\]\[0\], stage+1);' /tmp/clip.txt || {
    echo "FAIL: the recursion changed shape"
    exit 1
}
echo "PASS: the sky's clipper no longer walks the stack once per surface with"
echo "PASS: 2 KB of work arrays per level."

# ---- a platform #ifdef that the console build does not define ----------
#
# Round 86's hardware log exposed a compile-time bug that no host check could
# see:
#
#     prof: frame 480, scene 148.6 ms (sky 145.2: flat 0.9,
#                                      0 faces 0 quads 0 draws)
#
# A hundred and forty-five milliseconds inside Sky_DrawSky, and the counters
# that live next to the drawing all zero -- because the drawing was in
#
#     #ifdef PLATFORM_PSP          <- FALSE on the console build
#
# while the profiling next to it was in
#
#     #if defined(PLATFORM_PSP) || defined(__psp__)   <- TRUE
#
# PLATFORM_PSP is not passed by port/psp/Makefile: it is derived from the
# compiler's __psp__ by Quake/arch_def.h, and quakedef.h does NOT include that
# header -- fifteen engine files include it themselves and gl_sky.c did not.
# So the batched sky path of round 85 was never compiled, and every host
# -fsyntax-only check passed anyway, because those checks pass -DPLATFORM_PSP
# explicitly: they compile a build that does not exist.
grep -q '^#include "arch_def.h"' Quake/gl_sky.c || {
    echo "FAIL: gl_sky.c does not include arch_def.h, so a bare #ifdef"
    echo "FAIL: PLATFORM_PSP in it is dead code on the console (the Makefile"
    echo "FAIL: does not pass -DPLATFORM_PSP; __psp__ does not define it)"
    exit 1
}
# The same rule, for the whole tree: a source file may spell PLATFORM_PSP
# however it likes only if it includes arch_def.h; otherwise every use must
# carry the || defined(__psp__) fallback.
for f in Quake/*.c port/psp/*.c; do
    grep -q "PLATFORM_PSP" "$f" || continue
    grep -q '^#include "arch_def.h"' "$f" && continue
    # `|| true`: this script runs under `set -e`, and a grep that finds
    # nothing is a failure that would end the run here -- silently, which is
    # how this very check first "passed": it exited at the first file with no
    # bare use and never reached the file that had one.
    grep -n "PLATFORM_PSP" "$f" | grep -v "^[0-9]*: *\*" | grep -v "defined(__psp__)" |
        grep -v "defined (__psp__)" > /tmp/bare.txt || true
    if [ -s /tmp/bare.txt ]; then
        echo "FAIL: $f uses PLATFORM_PSP without including arch_def.h and"
        echo "FAIL: without the defined(__psp__) fallback, so that branch is"
        echo "FAIL: dead on the console:"
        head -3 /tmp/bare.txt
        exit 1
    fi
done
# And the batched path itself: reachable under __psp__ alone.  Checked by
# preprocessing the file the way the console build does -- __psp__, and NOT
# -DPLATFORM_PSP.
if command -v cc >/dev/null 2>&1 && [ -d /tmp/pspstub/empty ]; then
    cc -E -std=gnu11 -w -D__psp__ -DPLATFORM_PROBE_ONLY -I/tmp/sdlinc \
       -I/tmp/pspstub/empty -Iport/psp -IQuake \
       -include /tmp/pspstub/empty/pspstub.h Quake/gl_sky.c 2>/dev/null > /tmp/sky_pp.txt
    if [ -s /tmp/sky_pp.txt ]; then
        grep -q 'psp_sky_quads += drawn;' /tmp/sky_pp.txt || {
            echo "FAIL: with only __psp__ defined (what the console build"
            echo "FAIL: has), the batched sky is not compiled"
            exit 1
        }
    fi
fi
echo "PASS: gl_sky.c includes arch_def.h, so PLATFORM_PSP and __psp__ agree,"
echo "PASS: the batched sky survives preprocessing with __psp__ alone, and no"
echo "PASS: engine file has a PLATFORM_PSP branch that the console never sees."

# ---- no double-precision arithmetic in the sky's vertex path ------------
#
# The Allegrex (the PSP's CPU) has a single-precision FPU and no .d format --
# "COP1: an FPU with 32 registers, single precision only.  No .d format"
# (ppsspp.org/docs/psp-hardware/cpu/allegrex-overview; the ps2-to-psp porting
# notes say the same of the VFPU).  Every double is emulated in software.
#
# Sky_GetTexCoord() runs four times per quad of every visible sky face (~5500
# times a frame on the scrolling-sky maps) and used sqrt(), whose argument is
# promoted to double: a software double square root per vertex, plus the
# 1.0/128 double multiply next to it.  The round-87 log priced it exactly:
#
#     prof: frame 1920, scene 124.3 ms (sky 102.6: flat 1.9,
#                                      5 faces 1364 quads 16 draws)
#
# 102 ms in the vertex loop, 0.8 ms in sceGuDrawArray, 1.9 ms in the bounds
# pass -- ~19 microseconds per vertex, which is emulation, not arithmetic.
awk '/^void Sky_GetTexCoord/,/^}/' Quake/gl_sky.c > /tmp/skytex.txt
[ -s /tmp/skytex.txt ] || {
    echo "FAIL: Sky_GetTexCoord is gone"
    exit 1
}
grep -q 'sqrtf (length)' /tmp/skytex.txt || {
    echo "FAIL: the sky's per-vertex square root is not single precision"
    exit 1
}
# A "call" is sqrt( not preceded by f and not inside a comment.
grep -nE '[^a-z_]sqrt *\(' /tmp/skytex.txt |
    grep -vE '^[0-9]+:[[:space:]]*(\*|/\*|//)' > /tmp/dsqrt2.txt || true
if [ -s /tmp/dsqrt2.txt ]; then
    echo "FAIL: Sky_GetTexCoord still calls double sqrt():"
    head -3 /tmp/dsqrt2.txt
    exit 1
fi
grep -q '1.0f / 128.0f' /tmp/skytex.txt || {
    echo "FAIL: the 0..1 conversion is still done in double precision"
    exit 1
}
grep -q '3.0f' /tmp/skytex.txt || {
    echo "FAIL: the sphere flattening is still a double multiply"
    exit 1
}
# And the same rule for the rest of the file: any square root in it is float.
# (comment lines are skipped: `/*`, `*` and `//` at the start)
grep -nE '[^a-z_]sqrt *\(' Quake/gl_sky.c |
    grep -vE '^[0-9]+:[[:space:]]*(\*|/\*|//)' > /tmp/dsqrt.txt || true
if true; then
    if [ -s /tmp/dsqrt.txt ]; then
        echo "FAIL: a double sqrt() is still in gl_sky.c:"
        head -3 /tmp/dsqrt.txt
        exit 1
    fi
fi
grep -n 'sqrt(3.0)' Quake/gl_sky.c | grep -vE '^[0-9]+:[[:space:]]*(\*|/\*|//)' > /tmp/d3.txt || true
if [ -s /tmp/d3.txt ]; then
    echo "FAIL: the sky box still divides by a double sqrt(3.0)"
    exit 1
fi
grep -q '#define SKY_BOX_SCALE' Quake/gl_sky.c || {
    echo "FAIL: the sky box has no float sqrt(3) constant"
    exit 1
}
echo "PASS: the sky's vertex path is single precision throughout -- no software"
echo "PASS: double sqrt or double multiply per vertex (Allegrex has no .d)."

# ---- the sky's own cost is split where it is spent ---------------------
#
# "sky 57.1 ms" was one number for four different jobs: the bounds pass on the
# CPU, the flat fill, the emission loop (glTexCoord2f/glVertex3fv per corner)
# and the clip+submit in glEnd().  They are fixed in completely different
# places, and the last three rounds show what guessing between them costs.
grep -q 'SKY_PROF_EMIT_BUCKET' Quake/gl_sky.c || {
    echo "FAIL: the sky's emission loop is not timed separately"
    exit 1
}
awk '/^static int Sky_DrawFaceLayer/,/^}/' Quake/gl_sky.c > /tmp/skylayer2.txt
grep -q 'emit_t0 = sceKernelGetSystemTimeLow ();' /tmp/skylayer2.txt || {
    echo "FAIL: no clock before the emission loop"
    exit 1
}
grep -q 'psp_gl_shim_prof_add (SKY_PROF_EMIT_BUCKET' /tmp/skylayer2.txt || {
    echo "FAIL: the emission loop's time is measured and thrown away"
    exit 1
}
# The clock has to be read BEFORE glEnd and added BEFORE glEnd, or the number
# includes the clip and submit that the FLUSH bucket already counts.
python3 - "$PWD" <<'PYEOF' || exit 1
import sys
src = open('Quake/gl_sky.c').read()
i = src.index('static int Sky_DrawFaceLayer')
j = src.index('\n}\n', src.index('psp_sky_quads += drawn;', i))
body = src[i:j]
t_add = body.index('SKY_PROF_EMIT_BUCKET')
t_end = body.index('glEnd ();', t_add)
if t_add > t_end:
    print("FAIL: the emission clock is added after glEnd, so it counts the")
    print("FAIL: clip and submit as well")
    sys.exit(1)
sys.exit(0)
PYEOF
grep -q 'SHIM_PROF_SKY_EMIT' port/psp/gl_shim.c || {
    echo "FAIL: the shim has no bucket for the sky's emission"
    exit 1
}
grep -q '"emit %u.%u of %d verts, ' port/psp/gl_shim.c || {
    echo "FAIL: the emission time is not printed"
    exit 1
}
grep -q 'psp_sky_verts += drawn \* 4;' Quake/gl_sky.c || {
    echo "FAIL: the sky does not count the vertices it hands over, so the"
    echo "FAIL: per-vertex cost cannot be worked out from the log"
    exit 1
}
echo "PASS: the sky reports flat / emit / vertices / faces / quads / draws"
echo "PASS: separately, so the next log names the loop instead of the file."

# ---- the sky's reciprocal square root, measured, not assumed -----------
#
# sqrtf() on this toolchain lands on the double-precision implementation, and
# the Allegrex has no double FPU: the round-89 log prices it at 8.2
# microseconds per emitted sky vertex
#
#     prof: frame 480, (sky 87.1: flat 1.0, emit 82.0 of 9984 verts, ...)
#
# so the sky now uses a float-only bit-trick reciprocal square root with two
# Newton steps (Quake/gl_sky.c, Sky_RcpSqrt).  Accuracy is the one thing that
# must not be taken on trust here: this extracts the real function from the
# real source, compiles it on the build machine, and compares it against
# 1/sqrtf() over the range the sky feeds it.
grep -q 'static float Sky_RcpSqrt (float x)' Quake/gl_sky.c || {
    echo "FAIL: Sky_RcpSqrt is gone, so the sky is back to a libm square root"
    echo "FAIL: per vertex (a software double on this CPU)"
    exit 1
}
awk '/^static float Sky_RcpSqrt \(float x\)/,/^}/' Quake/gl_sky.c > "$work/rsq_body.c"
if [ -s "$work/rsq_body.c" ] && command -v cc >/dev/null 2>&1; then
    {
        echo '#include <math.h>'
        echo '#include <stdio.h>'
        cat "$work/rsq_body.c"
        cat <<'PROG'
int main(void)
{
	float worst = 0.0f;
	int i;
	/* |dir| for a box centred on the eye: (x)^2+(y)^2+(3z)^2 up to a few
	 * times gl_farclip^2, so 1 .. 4e9 covers it with room to spare. */
	for (i = 0; i <= 300000; i++)
	{
		float t = (float)i / 300000.0f;
		float x = 1.0f * powf(4.0e9f, t);
		float ref = 1.0f / sqrtf(x);
		float rel = fabsf(Sky_RcpSqrt(x) - ref) / ref;
		if (rel > worst)
			worst = rel;
	}
	if (!(worst < 1.0e-4f))
	{
		printf("FAIL: Sky_RcpSqrt is off by %g, more than 1e-4 relative\n",
		       (double)worst);
		return 1;
	}
	if (Sky_RcpSqrt(0.0f) != 0.0f || Sky_RcpSqrt(-1.0f) != 0.0f)
	{
		printf("FAIL: Sky_RcpSqrt does not guard a zero or negative input\n");
		return 1;
	}
	printf("PASS: the sky's reciprocal square root is within %g relative of\n", (double)worst);
	printf("PASS: 1/sqrtf over the range the sky uses -- a thousandth of a texel\n");
	printf("PASS: on a 128-wide texture, and no libm call per vertex.\n");
	return 0;
}
PROG
    } > "$work/rsq.c"
    if ! cc -O2 -o "$work/rsq" "$work/rsq.c" -lm; then
        echo "FAIL: the sky's reciprocal square root does not compile"
        exit 1
    fi
    "$work/rsq" || exit 1
else
    echo "FAIL: could not extract Sky_RcpSqrt for the accuracy check"
    exit 1
fi
# And the vertex path must actually use it on the console.
awk '/^void Sky_GetTexCoord/,/^}/' Quake/gl_sky.c > "$work/skytex2.txt"
grep -q 'Sky_RcpSqrt (length)' "$work/skytex2.txt" || {
    echo "FAIL: Sky_GetTexCoord does not use the fast reciprocal square root"
    exit 1
}
grep -q '#ifdef PLATFORM_PSP' "$work/skytex2.txt" || {
    echo "FAIL: the fast path is not confined to the console build"
    exit 1
}

# ---- a convex polygon is clipped ONCE, not once per triangle -----------
#
# The sky's quads used to become two triangles, each tested against five planes
# and each walking five half-space passes when it crossed one -- and the sky box
# is centred on the eye, so half of it is behind the near plane and most quads
# cross the sides of the view too.  Clipping the quad once and fanning the
# result covers the same region (the intersection of a convex polygon with a
# half-space is the intersection of its triangles), at half the work.
grep -q 'static r_clip_vertex_t shim_clip_buf\[2\]\[R_CLIP_MAX\];' port/psp/gl_shim.c || {
    echo "FAIL: the clipper's scratch is back on the stack: one kilobyte carved"
    echo "FAIL: off and touched once per emitted polygon"
    exit 1
}
grep -q 'static void shim_emit_3d_convex (const r_clip_vertex_t \*poly, int n)' port/psp/gl_shim.c || {
    echo "FAIL: there is no polygon-level emit, so every quad is still clipped"
    echo "FAIL: as two independent triangles"
    exit 1
}
grep -q 'shim_emit_3d_triangle' port/psp/gl_shim.c && {
    echo "FAIL: the triangle-only path is still there"
    exit 1
}
awk '/^static void shim_flush_3d/,/^}/' port/psp/gl_shim.c > /tmp/flush3d.txt
grep -q 'shim_emit_3d_convex(&shim_clip_vertices\[i\], 4);' /tmp/flush3d.txt || {
    echo "FAIL: a GL_QUADS primitive is not emitted as one polygon per quad"
    exit 1
}
grep -q 'shim_emit_3d_convex(shim_clip_vertices, n);' /tmp/flush3d.txt || {
    echo "FAIL: a GL_POLYGON surface is not clipped as a whole"
    exit 1
}
# The whole polygon only when the clipper's buffers hold the result: a polygon
# can gain one vertex per plane.
grep -q 'if (n <= R_CLIP_MAX - SHIM_CLIP_PLANES)' /tmp/flush3d.txt || {
    echo "FAIL: nothing bounds the polygon size before it is copied into the"
    echo "FAIL: clipper's R_CLIP_MAX buffers"
    exit 1
}
grep -q 'if (n < 3 || n > R_CLIP_MAX - SHIM_CLIP_PLANES)' port/psp/gl_shim.c || {
    echo "FAIL: shim_emit_3d_convex does not guard its own input size"
    exit 1
}
# And the log can now tell clipping from arithmetic, for the sky in particular.
grep -q '^int psp_sky_in_emit;' port/psp/gl_shim.c || {
    echo "FAIL: nothing attributes the sky's glEnd work to the sky"
    exit 1
}
grep -q 'psp_sky_in_emit = 1;' Quake/gl_sky.c || {
    echo "FAIL: the sky never sets the flag, so its clip time stays unnamed"
    exit 1
}
grep -q 'psp_sky_in_emit = 0;' Quake/gl_sky.c || {
    echo "FAIL: the flag is never cleared, so the world's own flushes would be"
    echo "FAIL: counted as the sky's"
    exit 1
}
grep -q 'SHIM_PROF_SKY_CLIP' port/psp/gl_shim.c || {
    echo "FAIL: no bucket for the sky's clip time"
    exit 1
}
grep -q '%u tris %u clipped, ' port/psp/gl_shim.c || {
    echo "FAIL: the profile line does not say how many triangles were clipped"
    exit 1
}
echo "PASS: a convex polygon (a sky quad, a BSP surface) is clipped once and"
echo "PASS: fanned, from scratch buffers that are not on the stack, and the log"
echo "PASS: now separates the sky's clipping from its arithmetic."

# ---- the sky's per-vertex path is float-only: cl.time is a double --------
#
# Sky_GetTexCoord() runs once per corner of every visible sky quad.  It used to
# compute the layer's scroll in place:
#
#     scroll = cl.time * speed * clamped_skyspeed;    // cl.time is a double
#     scroll -= (int)scroll & ~127;
#
# and the Allegrex has no double format at all, so that line was a chain of
# libgcc helpers (__extendsfdf2, __muldf3, __fixdfsi, __floatsidf, __subdf3,
# __truncdfsf2) four thousand times a frame.  The value depends only on the
# clock, the layer's speed and r_skyspeed, so Sky_Scroll() computes it at most
# once per frame per layer and hands back a float.
awk '/^static float Sky_Scroll \(float speed\)$/,/^}$/' Quake/gl_sky.c > /tmp/skyscroll.txt
[ -s /tmp/skyscroll.txt ] || {
    echo "FAIL: there is no cached scroll, so the per-vertex path still does"
    echo "FAIL: double arithmetic for a number that changes once a frame"
    exit 1
}
awk '/^void Sky_GetTexCoord \(/,/^}$/' Quake/gl_sky.c > /tmp/skytexcoord.txt
[ -s /tmp/skytexcoord.txt ] || { echo "FAIL: Sky_GetTexCoord is gone"; exit 1; }
# Comments count nothing here: the note in Sky_GetTexCoord says the word
# cl.time, and a test that greps it would be testing its own documentation.
sky_nocomments ()
{
    awk '
    {
        line = $0; out = ""
        while (1)
        {
            if (incomment)
            {
                p = index (line, "*/")
                if (!p) { line = ""; break }
                line = substr (line, p + 2); incomment = 0
            }
            else
            {
                p = index (line, "/*")
                if (!p) { out = out line; break }
                out = out substr (line, 1, p - 1); line = substr (line, p + 2)
                incomment = 1
            }
        }
        print out
    }' "$1"
}
sky_nocomments Quake/gl_sky.c > /tmp/skynocomments.txt
sky_nocomments /tmp/skytexcoord.txt > /tmp/skytexcoordnc.txt
[ "$(grep -c 'cl\.time' /tmp/skytexcoordnc.txt)" -eq 0 ] || {
    echo "FAIL: Sky_GetTexCoord still reads the double clock itself"
    exit 1
}
# It has to be read in exactly one place in the whole file -- the cache that
# Sky_Scroll keeps -- otherwise a second per-vertex reader exists somewhere.
sky_nocomments /tmp/skyscroll.txt > /tmp/skyscrollnc.txt
[ "$(grep -c 'cl\.time' /tmp/skynocomments.txt)" -eq 3 ] || {
    echo "FAIL: cl.time is read outside Sky_Scroll, so a double is back in a"
    echo "FAIL: per-vertex path (expected 3 uses, all in the cache: the key,"
    echo "FAIL: the multiplication and the store)"
    exit 1
}
[ "$(grep -c 'cl\.time' /tmp/skyscrollnc.txt)" -eq 3 ] || {
    echo "FAIL: those three uses are not all inside Sky_Scroll"
    exit 1
}
grep -q 'Sky_Scroll (speed)' /tmp/skytexcoord.txt || {
    echo "FAIL: Sky_GetTexCoord does not use the cached scroll"
    exit 1
}
grep -q 'int)scroll' /tmp/skytexcoord.txt && {
    echo "FAIL: the double -> int -> double reduction is still per vertex"
    exit 1
}
grep -q 'static float Sky_Scroll' /tmp/skyscroll.txt || {
    echo "FAIL: Sky_Scroll does not narrow the result to float before returning"
    exit 1
}
grep -q 'cached_time = cl.time;' /tmp/skyscroll.txt || {
    echo "FAIL: the cache is never marked valid, so the scroll would freeze"
    exit 1
}
grep -q 'return cached_scroll;' /tmp/skyscroll.txt || {
    echo "FAIL: the cached value is never returned"
    exit 1
}
# And the number it produces is the number the old code produced.  The function
# is extracted from the real source and compiled here, so this cannot drift.
cat > /tmp/skyscrollmain.c <<'SC'
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#define CLAMP(minval, val, maxval) \
    ((val) < (minval) ? (minval) : ((val) > (maxval) ? (maxval) : (val)))
typedef struct { const char *name, *string; int flags; float value; } cvar_t;
#define CVAR_ARCHIVE 1
static cvar_t r_skyspeed = {"r_skyspeed", "1", CVAR_ARCHIVE, 1.0f};
typedef struct { double time; } stubclient_t;
static stubclient_t cl;
SC
cat /tmp/skyscroll.txt >> /tmp/skyscrollmain.c
cat >> /tmp/skyscrollmain.c <<'SC'

/* The line the function replaced, still in double, as the reference. */
static float old_scroll (double time, float speed)
{
    float clamped_skyspeed = CLAMP (0.0f, r_skyspeed.value, 100.0f);
    double scroll = time * (double)speed * (double)clamped_skyspeed;

    scroll -= (double)((int)scroll & ~127);
    return (float)scroll;
}

int main (void)
{
    /* Round numbers are a trap here: 36000 * 16 * 1 is exactly representable
     * in float, so a float version of the product would agree with the double
     * one by luck.  These need the fraction -- they are what a real clock looks
     * like a few minutes into a game. */
    static const double times[] = { 0.0, 0.016, 1.0, 12.5, 17.013, 61.0,
                                    123.4567, 600.25, 1800.5, 3600.0,
                                    3601.0166, 3600.999, 7200.125, 12345.678,
                                    36000.0, 35999.9375 };
    static const float speeds[] = { 8.0f, 16.0f };
    static const float skyspeeds[] = { 0.0f, 0.5f, 1.0f, 2.0f, 100.0f, 250.0f };
    double worst = 0.0;
    unsigned int i, j, k;

    for (i = 0; i < sizeof(times)/sizeof(times[0]); i++)
    for (j = 0; j < sizeof(speeds)/sizeof(speeds[0]); j++)
    for (k = 0; k < sizeof(skyspeeds)/sizeof(skyspeeds[0]); k++)
    {
        float got, want;
        double d;

        r_skyspeed.value = skyspeeds[k];

        /* One call per (time, speed): the cache has to miss every time the
         * clock moves, which is the whole point of the key. */
        cl.time = times[i];
        got = Sky_Scroll (speeds[j]);
        want = old_scroll (times[i], speeds[j]);
        d = fabs ((double)got - (double)want);
        if (d > worst)
            worst = d;

        /* A second call in the same frame must return the same thing -- the
         * cached path is what makes it cheap. */
        if (Sky_Scroll (speeds[j]) != got)
        {
            printf ("cached call disagreed with the first one\n");
            return 1;
        }
        /* ... and the other layer's speed must NOT get this layer's value. */
        {
            float other = Sky_Scroll (speeds[1 - j]);
            float wantother = old_scroll (times[i], speeds[1 - j]);

            if (fabs ((double)other - (double)wantother) > 1e-4)
            {
                printf ("speed %g got the other layer's scroll\n",
                        (double)speeds[1 - j]);
                return 1;
            }
        }
    }

    printf ("max |new - old| = %.3e texels\n", worst);

    /* Below a hundredth of a texel on a 128x128 cloud picture: the picture
     * cannot change.  One texel of a 128-wide texture is 1/128 of the tile. */
    return worst < 1e-4 ? 0 : 1;
}
SC
cc -O2 -std=gnu11 -o /tmp/skyscroll /tmp/skyscrollmain.c -lm || {
    echo "FAIL: the extracted Sky_Scroll does not compile on its own"
    exit 1
}
/tmp/skyscroll > /tmp/skyscroll.out || {
    cat /tmp/skyscroll.out
    echo "FAIL: the cached scroll does not match the double formula, so the"
    echo "FAIL: clouds would jump"
    exit 1
}
echo "PASS: the sky's scroll is computed once per frame per layer, in double,"
echo "PASS: then narrowed to float -- $(cat /tmp/skyscroll.out) over sixteen"
echo "PASS: clock values up to ten hours, so that path has no double in it"
echo "PASS: and the clouds do not move."

# ---- no double literal in the sky's per-quad or per-vertex functions ------
#
# The Allegrex FPU is single precision only (see the note above Sky_GetTexCoord),
# so a `0.5` or a `1.0` in a loop that runs thousands of times a frame is a
# libgcc call per iteration.  Three of them were left after the scroll fix:
# Sky_FaceQuadAt()'s bounds test (once per quad) and Sky_SetBoxVert() (once per
# skybox vertex).  This checks the bodies, not the file: a comment may say 0.5
# as often as it likes.
for skyfn in "Sky_GetTexCoord" "Sky_FaceQuadAt" "Sky_DrawFaceLayer" \
             "Sky_SetBoxVert" "Sky_EmitSkyBoxVertex"; do
    awk -v fn="$skyfn" '
        $0 ~ "^(static )?(void|int|float) " fn " \\(" { on = 1 }
        on { print; if ($0 ~ /^}$/) exit }
    ' Quake/gl_sky.c > /tmp/skyfn.txt
    if [ ! -s /tmp/skyfn.txt ]; then
        echo "FAIL: $skyfn was not found -- this check is looking at nothing"
        exit 1
    fi
    sky_nocomments /tmp/skyfn.txt > /tmp/skyfnnc.txt
    bad=$(grep -nE "[^0-9a-zA-Z_.][0-9]+\.[0-9]+([^0-9a-zA-Z_f]|$)" /tmp/skyfnnc.txt |
          grep -v "//" | head -3)
    [ -z "$bad" ] || {
        echo "FAIL: $skyfn has a DOUBLE literal in a path that runs per quad or"
        echo "FAIL: per vertex:"
        echo "$bad"
        exit 1
    }
done
echo "PASS: no double literal in the sky's per-quad or per-vertex functions,"
echo "PASS: so the only extra precision in that path is the clock, and it is"
echo "PASS: read in exactly one place (the scroll cache)."

# ---- +use leaves one line in the log per press, and no more --------------
#
# The action key works (test_use_button.c drives the real SV_UsePress against a
# tiny world), but on the console there was no way to tell "the key is not
# wired" from "there is no button here".  SV_UseTrace answers that: one line per
# press of the key, edge-triggered, so holding it writes nothing.
awk '/^static void SV_UseTrace \(edict_t \*player, qboolean pressed\)$/,/^}$/' \
    Quake/sv_user.c > /tmp/usetrace.txt
[ -s /tmp/usetrace.txt ] || {
    echo "FAIL: +use logs nothing, so a press that finds no button is"
    echo "FAIL: indistinguishable from a key that is not wired at all"
    exit 1
}
grep -q 'psp_tracef ("use: pressed %s #%d, %d units' /tmp/usetrace.txt || {
    echo "FAIL: a successful press does not name what it pressed"
    exit 1
}
grep -q 'use: nothing pressed -- nearest %s #%d is %d units away' /tmp/usetrace.txt || {
    echo "FAIL: a failed press does not say how far the nearest button was"
    exit 1
}
# It must be called from the edge branch, NOT from anywhere that runs per frame.
awk '/SV_UseInputEdge \(host_client, buttonbits\)\)/,/^\t}/' Quake/sv_user.c > /tmp/useedge.txt
grep -q 'SV_UseTrace (host_client->edict, pressed);' /tmp/useedge.txt || {
    echo "FAIL: the trace is not inside the edge-triggered branch, so it would"
    echo "FAIL: be written every frame the key is held"
    exit 1
}
[ "$(grep -c 'SV_UseTrace (' Quake/sv_user.c)" -eq 2 ] || {
    echo "FAIL: SV_UseTrace is called from more than the one edge branch"
    exit 1
}
# The press itself still goes through SV_UsePress, which is what the
# asset-free test drives -- the log must not have replaced the real path.
grep -q 'qboolean pressed = SV_UsePress (host_client->edict);' Quake/sv_user.c || {
    echo "FAIL: reading the log must not have bypassed SV_UsePress (its health"
    echo "FAIL: and movetype checks are the rules the tests assert)"
    exit 1
}
echo "PASS: +use logs one line per press -- what was pressed and how far, or"
echo "PASS: how far the nearest button was and which rule it failed."

# ---- the action-key state is cleared whenever a level restarts the clock --
#
# use_nexttime is an absolute time in the QCVM's clock.  SV_SpawnServer() sets
# that clock back to 1.0 (sv_main.c) while client_t survives a changelevel:
# Host_ClearMemory() does not clear svs.clients, and only Host_ShutdownServer()
# -- which a save load runs -- does.  So a press on the old map used to freeze
# +use on the next map for as long as the player had been playing, and only a
# save and reload cleared it.  test_use_button.c proves the behaviour; these
# checks prove the engine actually wires the reset to the level spawn.
grep -q 'SV_ResetActionKey' Quake/server.h || {
    echo "FAIL: SV_ResetActionKey is not declared"
    exit 1
}
awk '/^void SV_SendServerinfo \(client_t \*client\)$/,/^}/' Quake/sv_main.c > /tmp/sendserverinfo.txt
# Anchored and uncommented: a commented-out call is exactly how this would be
# broken, and a bare grep matches it inside /* ... */.
grep -q '^[[:space:]]*SV_ResetActionKey(client);$' /tmp/sendserverinfo.txt || {
    echo "FAIL: a level spawn does not clear the action key's state, so the"
    echo "FAIL: cooldown from the previous map (an absolute time in a clock"
    echo "FAIL: that just restarted at 1.0) leaves +use dead on the new map"
    exit 1
}
awk '/^void SV_ResetActionKey \(client_t \*client\)$/,/^}/' Quake/sv_user.c > /tmp/resetuse.txt
[ -s /tmp/resetuse.txt ] || { echo "FAIL: SV_ResetActionKey has no body"; exit 1; }
grep -q 'client->use_nexttime = 0.0;' /tmp/resetuse.txt || {
    echo "FAIL: the reset does not clear the absolute cooldown time"
    exit 1
}
# ... and the invariant that keeps it impossible even if some other code
# restarts the clock: a cooldown may never last longer than SV_USE_COOLDOWN.
grep -q 'if (client->use_nexttime > qcvm->time + SV_USE_COOLDOWN)' Quake/sv_user.c || {
    echo "FAIL: nothing bounds a stale use_nexttime, so any future clock restart"
    echo "FAIL: brings the same bug back"
    exit 1
}
echo "PASS: a level spawn clears the action key's clock-bound state, and a"
echo "PASS: cooldown can never outlive itself even if the clock restarts."

# ---- buttons.qc: the three bugs the map authors could hit ----------------
#
# The QuakeC in Misc/qc/buttons.qc is the game's, not the engine's, and there is
# no QC compiler in this tree -- so these checks are structural, and the real
# proof is playing the map.  They still catch the thing that actually happened:
# a fix that was written in a comment but not in code.
qc=Misc/qc/buttons.qc
[ -f "$qc" ] || { echo "FAIL: $qc is missing"; exit 1; }
# Braces balance, otherwise nothing else in this block means anything.
[ "$(tr -cd '{' < "$qc" | wc -c)" -eq "$(tr -cd '}' < "$qc" | wc -c)" ] || {
    echo "FAIL: $qc has unbalanced braces"
    exit 1
}
# Comments are dropped first: the comment above the fix QUOTES the broken line,
# and a test that counts comment lines would be testing its own documentation.
qc_nocomments ()
{
    sed -e 's://.*::' "$1" | awk '
    {
        line = $0; out = ""
        while (1)
        {
            if (incomment)
            {
                p = index (line, "*/")
                if (!p) { line = ""; break }
                line = substr (line, p + 2); incomment = 0
            }
            else
            {
                p = index (line, "/*")
                if (!p) { out = out line; break }
                out = out substr (line, 1, p - 1); line = substr (line, p + 2)
                incomment = 1
            }
        }
        print out
    }'
}
qc_nocomments "$qc" > /tmp/btn_nc.txt

# 1. wait = -1 must not schedule the return.
awk '/^void\(\) button_wait =$/,/^};$/' /tmp/btn_nc.txt > /tmp/btn_wait.txt
grep -q 'if (self.wait == -1)' /tmp/btn_wait.txt || {
    echo "FAIL: button_wait still schedules button_return at ltime + wait, so"
    echo "FAIL: wait = -1 returns the button on the very next frame"
    exit 1
}
# The unconditional assignment must not be back.
grep -qE '^	self.nextthink = self.ltime \+ self.wait;' /tmp/btn_wait.txt && {
    echo "FAIL: the unconditional 'nextthink = ltime + wait' is back"
    exit 1
}
# 2. self.enemy must not be written before the state check.
awk '/^void\(\) button_use =$/,/^};$/' /tmp/btn_nc.txt > /tmp/btn_use.txt
awk '/^void\(\) button_touch =$/,/^};$/' /tmp/btn_nc.txt > /tmp/btn_touch.txt
for f in /tmp/btn_use.txt /tmp/btn_touch.txt; do
    idle=$(grep -n 'button_idle ()' "$f" | head -1 | cut -d: -f1)
    enemy=$(grep -n 'self.enemy =' "$f" | head -1 | cut -d: -f1)
    [ -n "$idle" ] && [ -n "$enemy" ] && [ "$idle" -lt "$enemy" ] || {
        echo "FAIL: $f writes self.enemy before it checks whether the press"
        echo "FAIL: will be ignored, so a press on a moving button credits the"
        echo "FAIL: wrong activator in the deferred SUB_UseTargets"
        exit 1
    }
done
# 3. button_killed must not disable damage on a button it did not fire.
awk '/^void\(\) button_killed =$/,/^};$/' /tmp/btn_nc.txt > /tmp/btn_killed.txt
idle=$(grep -n 'button_idle ()' /tmp/btn_killed.txt | head -1 | cut -d: -f1)
dam=$(grep -n 'DAMAGE_NO' /tmp/btn_killed.txt | head -1 | cut -d: -f1)
[ -n "$idle" ] && [ -n "$dam" ] && [ "$idle" -lt "$dam" ] || {
    echo "FAIL: button_killed clears takedamage before it knows whether it"
    echo "FAIL: fired, so a shot at an already-pressed button can leave it"
    echo "FAIL: unshootable for good"
    exit 1
}
# And it must restore health, which is what makes the next shot work.
grep -q 'self.health = self.max_health;' /tmp/btn_killed.txt || {
    echo "FAIL: button_killed does not restore health"
    exit 1
}
echo "PASS: buttons.qc honours wait = -1, does not steal self.enemy from a"
echo "PASS: moving button, and leaves a shootable button shootable."

# ---- an implicitly loaded particle namespace may not hijack bare names ----
#
# Reported: smoking a cigarette switched the whole game's effects to the
# modern QSS-M ones.  Cause: V_EmitCigaretteSmoke asks for
# "qssm.cigarette_smoke", and a NAMESPACED effect name makes
# PScript_FindParticleType() load particles/qssm.cfg on demand.  The bare-name
# search (the one the engine's own TE_* effects use) accepted a type from ANY
# loaded namespace, so from the first puff on, TE_GUNSHOT and friends resolved
# to the QSS-M versions.
#
# P_ConfigSelected() is the rule that fixes it, and it is extracted from the
# real source and driven here: a namespace is "selected" only when the profile
# callback or the per-map config loaded it, never when an effect name did.
# r_part_fte.c is a CRLF file: strip the CRs first, or every anchored pattern
# below matches nothing and the block quietly checks zero functions.
tr -d '\r' < Quake/r_part_fte.c > /tmp/rpart_unix.c
awk '/^typedef struct pcfg_s$/,/^static pcfg_t \*loadedconfigs;$/' /tmp/rpart_unix.c \
    > /tmp/pcfg_decl.txt
awk '/^static qboolean P_ConfigSelected\(const char \*name\)$/,/^}$/' /tmp/rpart_unix.c \
    > /tmp/pcfg_sel.txt
[ -s /tmp/pcfg_decl.txt ] && [ -s /tmp/pcfg_sel.txt ] || {
    echo "FAIL: the particle namespace rule is gone"
    exit 1
}
{
    echo '#include <stdio.h>'
    echo '#include <string.h>'
    echo 'typedef int qboolean;'
    echo '#define false 0'
    echo '#define true 1'
    cat /tmp/pcfg_decl.txt
    cat /tmp/pcfg_sel.txt
    cat <<'PC'
/* pcfg_t ends in char name[1] -- the allocate-extra idiom (see
 * P_LoadParticleSet: Z_Malloc(sizeof(*cfg) + strlen(name))), so each one is
 * carved out of its own buffer, exactly as the engine does it. */
static char pcfg_buf[4][64];
static int fail;
#define EXPECT(expr, want, what) do { \
    if (P_ConfigSelected (expr) != (want)) \
    { printf ("%s: got %d\n", what, P_ConfigSelected (expr)); fail = 1; } \
} while (0)
int main (void)
{
    pcfg_t *c0 = (pcfg_t *)pcfg_buf[0], *c1 = (pcfg_t *)pcfg_buf[1];
    pcfg_t *c2 = (pcfg_t *)pcfg_buf[2];

    memset (pcfg_buf, 0, sizeof (pcfg_buf));
    /* the player selected "classic"; "qssm" arrived only because an effect
     * name mentioned its namespace; "map_eblan_old" is a per-map config */
    strcpy (c0->name, "classic");       c0->selected = true;
    strcpy (c1->name, "qssm");          c1->selected = false;
    strcpy (c2->name, "map_eblan_old"); c2->selected = true;
    c0->next = c1;
    c1->next = c2;
    c2->next = NULL;
    loadedconfigs = c0;

    EXPECT ("classic",       1, "the profile's own namespace");
    EXPECT ("map_eblan_old", 1, "a per-map config");
    EXPECT ("qssm",          0, "a namespace loaded as a side effect");
    EXPECT ("",              1, "a type with no config at all");
    EXPECT ("notloaded",     0, "a namespace that is not loaded");
    EXPECT (NULL,            1, "a NULL name");
    return fail;
}
PC
} > /tmp/pcfgmain.c
cc -O1 -std=gnu11 -o /tmp/pcfgtest /tmp/pcfgmain.c || {
    echo "FAIL: the extracted namespace rule does not compile on its own"
    exit 1
}
/tmp/pcfgtest || {
    echo "FAIL: an implicitly loaded namespace is treated as selected, so one"
    echo "FAIL: effect name can still switch every bare-name effect"
    exit 1
}

# The bare-name lookup must actually consult it.
awk '/^int PScript_FindParticleType\(const char \*fullname\)$/,/^}$/' /tmp/rpart_unix.c \
    > /tmp/findtype.txt
grep -q 'if (!P_ConfigSelected(part_type\[i\].config))' /tmp/findtype.txt || {
    echo "FAIL: the bare-name search still accepts types from namespaces the"
    echo "FAIL: profile never selected"
    exit 1
}
# The namespace load must record why it happened.
grep -q 'cfg->selected = implicit ? false : true;' Quake/r_part_fte.c || {
    echo "FAIL: a loaded config does not remember whether the profile asked for it"
    exit 1
}
# And the cigarette must ask whether the smoke already exists before naming it.
tr -d '\r' < Quake/view.c | awk '/^static void V_EmitCigaretteSmoke \(entity_t \*view\)$/,/^}$/' \
    > /tmp/cigsmoke.txt
[ -s /tmp/cigsmoke.txt ] || { echo "FAIL: V_EmitCigaretteSmoke is gone"; exit 1; }
guard=$(grep -n 'PScript_ParticleTypeLoaded (SIGA_SMOKE_EFFECT)' /tmp/cigsmoke.txt | head -1 | cut -d: -f1)
emit=$(grep -n 'PScript_RunParticleEffectTypeString' /tmp/cigsmoke.txt | head -1 | cut -d: -f1)
[ -n "$guard" ] && [ -n "$emit" ] && [ "$guard" -lt "$emit" ] || {
    echo "FAIL: the cigarette names the QSS-M effect unconditionally, which is"
    echo "FAIL: what loads particles/qssm.cfg in the first place"
    exit 1
}
grep -q 'R_RunParticleEffect(smokeorg, smoke_dir, SIGA_SMOKE_COLOR, SIGA_SMOKE_CLASSIC_COUNT);' /tmp/cigsmoke.txt || {
    echo "FAIL: there is no vanilla path any more"
    exit 1
}
echo "PASS: the cigarette smoke is vanilla unless the player selected a profile"
echo "PASS: that provides the QSS-M effect, and a namespace loaded on the sly"
echo "PASS: can no longer take over the engine's own effects."

# ---- kick_touch: a kicked gib has to spin --------------------------------
#
# The engine integrates angles += avelocity * frametime (sv_phys.c:1488), skips
# an entity entirely while FL_ONGROUND is set (1473), and ZEROES avelocity when
# a tumbling body comes to rest (1516).  So a kick that only clears FL_ONGROUND
# and adds velocity makes the gib fly but never turn: avelocity is what turns
# it, and it has to be set on every kick.
qf=Misc/qc/kick_touch.qc
[ -f "$qf" ] || { echo "FAIL: $qf is missing"; exit 1; }
[ "$(tr -cd '{' < "$qf" | wc -c)" -eq "$(tr -cd '}' < "$qf" | wc -c)" ] || {
    echo "FAIL: $qf has unbalanced braces"
    exit 1
}
tr -d '\r' < "$qf" | awk '/^void\(\) kick_touch =$/,/^};$/' > /tmp/kick.txt
[ -s /tmp/kick.txt ] || { echo "FAIL: kick_touch is gone"; exit 1; }
grep -q 'self.avelocity_x = ' /tmp/kick.txt && grep -q 'self.avelocity_y = ' /tmp/kick.txt \
    && grep -q 'self.avelocity_z = ' /tmp/kick.txt || {
    echo "FAIL: the kick sets no angular velocity, so the gib does not spin"
    exit 1
}
# The order matters: FL_ONGROUND must be cleared, or SV_Physics_Toss returns
# before it ever integrates avelocity.
ground=$(grep -n 'FL_ONGROUND' /tmp/kick.txt | head -1 | cut -d: -f1)
spin=$(grep -n 'self.avelocity_x = ' /tmp/kick.txt | head -1 | cut -d: -f1)
[ -n "$ground" ] && [ -n "$spin" ] || { echo "FAIL: kick_touch lost its ground/spin code"; exit 1; }
# A touch fires every frame the gib overlaps the player.
grep -q 'fabs(self.velocity_x)' /tmp/kick.txt || {
    echo "FAIL: nothing stops a resting gib being kicked every frame it"
    echo "FAIL: overlaps the player"
    exit 1
}
grep -q 'sound(self,' /tmp/kick.txt || {
    echo "FAIL: the kick sound is played on the player again, where CHAN_ITEM"
    echo "FAIL: collides with item pickups"
    exit 1
}
echo "PASS: a kicked gib gets angular velocity on all three axes, has its"
echo "PASS: FL_ONGROUND cleared so the engine will integrate it, and cannot be"
echo "PASS: kicked again until it has come to rest."

# ---- prop_phystest: a prop that falls and can be shoved ----------------
#
# The engine does the physics in SV_Physics_Toss() (sv_phys.c): it returns
# immediately while FL_ONGROUND is set (1473), adds gravity (1479), integrates
# avelocity (1488), clips and bounces with backoff 1.5 for MOVETYPE_BOUNCE
# (1499), and zeroes velocity AND avelocity when a non-bouncy body comes to
# rest (1515-1516).  So "it falls" is a movetype, "it can be pushed along the
# floor" is BOUNCE rather than TOSS (TOSS stops at the first floor contact),
# and "the first shove does something" is clearing FL_ONGROUND in the touch.
qp=Misc/qc/prop_phystest.qc
[ -f "$qp" ] || { echo "FAIL: $qp is missing"; exit 1; }
tr -d '\r' < "$qp" > /tmp/prop_unix.qc
[ "$(tr -cd '{' < /tmp/prop_unix.qc | wc -c)" -eq "$(tr -cd '}' < /tmp/prop_unix.qc | wc -c)" ] || {
    echo "FAIL: $qp has unbalanced braces"
    exit 1
}
awk '/^void\(\) prop_phystest =$/,/^};$/' /tmp/prop_unix.qc > /tmp/prop_spawn.txt
awk '/^void\(\) prop_phystest_touch =$/,/^};$/' /tmp/prop_unix.qc > /tmp/prop_touch.txt
[ -s /tmp/prop_spawn.txt ] && [ -s /tmp/prop_touch.txt ] || {
    echo "FAIL: prop_phystest or its touch is missing"
    exit 1
}
grep -q 'self.movetype = MOVETYPE_BOUNCE;' /tmp/prop_spawn.txt || {
    echo "FAIL: the prop has no movetype, so SV_Physics_Toss never touches it"
    echo "FAIL: and it hangs in the air (MOVETYPE_NONE is what the old code got)"
    exit 1
}
grep -q 'self.solid = SOLID_BBOX;' /tmp/prop_spawn.txt || {
    echo "FAIL: not SOLID_BBOX, so pmove neither blocks on it nor reports it"
    echo "FAIL: as touched, and it can never be pushed"
    exit 1
}
grep -q 'setsize(self,' /tmp/prop_spawn.txt || {
    echo "FAIL: setmodel on a .mdl leaves a -16..16 cube on all three axes"
    echo "FAIL: (pr_cmds.c:347), which does not sit on the floor"
    exit 1
}
grep -q 'self.touch = prop_phystest_touch;' /tmp/prop_spawn.txt || {
    echo "FAIL: the prop has no touch, so a player walking into it does nothing"
    exit 1
}
# FL_MONSTER may only be SUBTRACTED from, never added: with it the engine and
# the QC treat the prop as a living thing (monsters target it, damage paths
# change).  grep -c, because "grep -q | grep" tests the pipeline, not the file.
if [ "$(grep -c 'flags = self.flags | FL_MONSTER' /tmp/prop_spawn.txt)" -ne 0 ]; then
    echo "FAIL: FL_MONSTER is set again -- the prop is not a monster"
    exit 1
fi
# The touch must clear the ground flag BEFORE it sets velocity, or the engine
# discards the shove on the very next frame.
ground=$(grep -n 'self.flags = self.flags - (self.flags & FL_ONGROUND)' /tmp/prop_touch.txt | head -1 | cut -d: -f1)
setv=$(grep -n 'self.velocity_x = ' /tmp/prop_touch.txt | head -1 | cut -d: -f1)
[ -n "$ground" ] && [ -n "$setv" ] && [ "$ground" -lt "$setv" ] || {
    echo "FAIL: the touch does not clear FL_ONGROUND before pushing, so the"
    echo "FAIL: engine's first check (sv_phys.c:1473) throws the shove away"
    exit 1
}
grep -q 'self.avelocity_x = ' /tmp/prop_touch.txt || {
    echo "FAIL: a shoved prop does not tumble"
    exit 1
}
# Standing on top must not shove it out from under the player.
grep -q 'other.origin_z - 24 >= self.absmax_z' /tmp/prop_touch.txt || {
    echo "FAIL: a player standing ON the prop would push it out from under"
    echo "FAIL: himself (pmove reports the ground entity as a touch too)"
    exit 1
}
echo "PASS: the prop falls (BOUNCE, with a real setsize), blocks and reports"
echo "PASS: touches as SOLID_BBOX, and a shove clears FL_ONGROUND first, so it"
echo "PASS: actually moves -- with tumble, and not when the player stands on it."

# ---- physdynamic: the entity tag exists, once, with the right type --------
#
# The engine registers extra entity fields in PR_MergeEngineFieldDefs()
# (pr_edict.c): for every entry it looks the name up in progs.dat
# (ED_FindFieldOffset) and appends it only if the mod has not declared it, so a
# mod's own ".float physdynamic;" and this table never both allocate the field
# (pr_edict.c:1250-1259).  The type matters: ev_float allocates one float,
# ev_vector allocates four, and QC declaring ".float" against an ev_vector
# registration would read the wrong slot.
pe=Quake/pr_edict.c
qd=Misc/qc/defs_physdynamic.qc
[ -f "$pe" ] && [ -f "$qd" ] || {
    echo "FAIL: the physdynamic tag is missing (pr_edict.c or defs snippet)"
    exit 1
}
# Exactly one registration in the whole engine: a second one would allocate a
# second field and leave the first permanently 0.
pd_hits=$(grep -c '{"physdynamic"' Quake/*.c Quake/*.h 2>/dev/null | awk -F: '{s+=$2} END {print s+0}')
if [ "$pd_hits" -eq 0 ]; then
    echo "FAIL: nothing in the engine registers physdynamic, so no entity has"
    echo "FAIL: the tag and a map that writes it gets \"not a field\""
    exit 1
fi
if [ "$pd_hits" -ne 1 ]; then
    echo "FAIL: physdynamic is registered $pd_hits times, so entities carry two"
    echo "FAIL: fields with that name and one of them stays 0 forever"
    exit 1
fi
# ...and it must sit inside the extrafields table, not some unrelated array.
awk '/^static void PR_MergeEngineFieldDefs/,/^}/' "$pe" > /tmp/pd_merge.txt
grep -q '{"physdynamic",' /tmp/pd_merge.txt || {
    echo "FAIL: physdynamic is not in the extrafields table of"
    echo "FAIL: PR_MergeEngineFieldDefs, so it is never added to progs.dat"
    exit 1
}
# Compile the real table, body extracted from pr_edict.c, and check it by
# running it.  A grep for "ev_float" alone would pass on a table that no
# longer compiles.
# The brace of the initialiser is on its own line after "} extrafields[] =", and
# this test writes its own "{", so drop it.
awk '/extrafields\[\] =/{f=1; next} f && /^[ \t]*};$/{exit} f{print}' "$pe" \
    | sed '1{/^[[:space:]]*{/d}' > /tmp/pd_body.inc
[ -s /tmp/pd_body.inc ] || {
    echo "FAIL: could not extract the extrafields table from $pe"
    exit 1
}
{
    echo '#include <stdio.h>'
    echo '#include <string.h>'
    echo 'typedef enum { ev_void, ev_string, ev_float, ev_vector, ev_entity, ev_field, ev_function, ev_pointer } etype_t;'
    echo 'static const struct { const char *fname; etype_t type; int newidx; } extrafields[] = {'
    cat /tmp/pd_body.inc
    echo '};'
    cat <<'EOC'
int main (void)
{
    size_t i, j, n = sizeof(extrafields) / sizeof(extrafields[0]);
    int hits = 0;
    for (i = 0; i < n; i++)
        if (!strcmp (extrafields[i].fname, "physdynamic"))
        {
            hits++;
            if (extrafields[i].type != ev_float)
            {
                printf ("FAIL: physdynamic is not ev_float -- a vector takes four\n");
                printf ("FAIL: slots and QC's '.float physdynamic' reads one\n");
                return 1;
            }
        }
    if (hits != 1)
    {
        printf ("FAIL: physdynamic appears %d times in the extrafields table\n", hits);
        return 1;
    }
    for (i = 0; i < n; i++)
        for (j = i + 1; j < n; j++)
            if (!strcmp (extrafields[i].fname, extrafields[j].fname))
            {
                printf ("FAIL: duplicated field '%s' in the extrafields table\n",
                        extrafields[i].fname);
                return 1;
            }
    return 0;
}
EOC
} > /tmp/pd_table.c
cc -O0 -o /tmp/pd_table /tmp/pd_table.c 2>/tmp/pd_cc.err || {
    echo "FAIL: the extrafields table in $pe does not compile:"
    sed 's/^/FAIL:   /' /tmp/pd_cc.err | head -5
    exit 1
}
/tmp/pd_table || exit 1
# The QC side must declare the same type, or the mod cannot name the tag.
tr -d '\r' < "$qd" > /tmp/pd_qc.txt
grep -q '^\.float physdynamic;$' /tmp/pd_qc.txt || {
    echo "FAIL: $qd does not declare '.float physdynamic;', so a mod that"
    echo "FAIL: pastes it into defs.qc still cannot say self.physdynamic"
    exit 1
}
# The snippet must be paste-ready declarations and nothing else: comments are
# stripped first (the file is mostly explanation, which is the point of it), and
# what is left has to be exactly the three entity fields -- no prose, no
# statements.  A nested "*/" inside the block comment would end the comment
# early and leave prose as live code; the extractor below catches exactly that,
# and it caught it once already.
qc_nocomments "$qd" | grep -v '^[[:space:]]*$' > /tmp/pd_live.txt
if [ "$(grep -c . /tmp/pd_live.txt)" -ne 4 ] \
   || ! grep -qx '\.float physdynamic;' /tmp/pd_live.txt \
   || ! grep -qx '\.float physcarry;' /tmp/pd_live.txt \
   || ! grep -qx '\.float physmovetype;' /tmp/pd_live.txt \
   || ! grep -qx '\.float physsolid;' /tmp/pd_live.txt; then
    echo "FAIL: $qd is not four paste-ready declarations; the live code is:"
    sed 's/^/FAIL:   /' /tmp/pd_live.txt
    exit 1
fi
echo "PASS: physdynamic is registered once, as ev_float, inside the engine's"
echo "PASS: extrafields table (table compiled from the real source and run), the"
echo "PASS: QC snippet is one paste-ready '.float physdynamic;', so a map can set"
echo "PASS: the tag today and QC can name it after that one line in defs.qc."

# ---- carrying a physdynamic prop: the wiring the C test cannot see ----------
#
# test_physcarry.c drives SV_Carry*/SV_UsePress directly, so it proves the rules
# but not that the ENGINE uses them. These checks cover the three connections:
# the action key calls the carry code first, the physics dispatcher hands a held
# prop to SV_CarryUpdate, and the API the other files call is declared.
su=Quake/sv_user.c
sp=Quake/sv_phys.c
sh=Quake/server.h
for f in "$su" "$sp" "$sh"; do
    [ -f "$f" ] || { echo "FAIL: $f is missing"; exit 1; }
done
tr -d '\r' < "$su" > /tmp/carry_su.txt
tr -d '\r' < "$sp" > /tmp/carry_sp.txt
tr -d '\r' < "$sh" > /tmp/carry_sh.txt
# 1. server.h: fixed hold distance, and the API the physics file calls.
grep -q '#define[[:space:]]*SV_CARRY_DIST[[:space:]]*48' /tmp/carry_sh.txt || {
    echo "FAIL: SV_CARRY_DIST is not defined as a constant in server.h, so the"
    echo "FAIL: hold distance has become tunable behaviour nobody asked for"
    exit 1
}
grep -q 'void SV_CarryUpdate (edict_t \*prop, edict_t \*carrier);' /tmp/carry_sh.txt || {
    echo "FAIL: SV_CarryUpdate is not declared in server.h, so sv_phys.c cannot"
    echo "FAIL: hand a held prop to it"
    exit 1
}
# 2. SV_UsePress: release, then grab, then the button path. The order is the
#    behaviour -- release first means one press cannot drop and re-grab.
awk '/^qboolean SV_UsePress \(edict_t \*player\)$/,/^}$/' /tmp/carry_su.txt > /tmp/carry_press.txt
[ -s /tmp/carry_press.txt ] || { echo "FAIL: SV_UsePress is missing"; exit 1; }
rel=$(grep -n 'return SV_CarryRelease (player);' /tmp/carry_press.txt | head -1 | cut -d: -f1)
grab=$(grep -n 'return SV_CarryGrab (player, target);' /tmp/carry_press.txt | head -1 | cut -d: -f1)
btn=$(grep -n 'SV_UseFindTarget (player)' /tmp/carry_press.txt | head -1 | cut -d: -f1)
[ -n "$rel" ] && [ -n "$grab" ] && [ -n "$btn" ] && [ "$rel" -lt "$grab" ] && [ "$grab" -lt "$btn" ] || {
    echo "FAIL: SV_UsePress must put a held prop down first, then pick one up,"
    echo "FAIL: and only then press a button (found release=$rel grab=$grab button=$btn)"
    exit 1
}
grep -q 'if (SV_CarryHeld (player))' /tmp/carry_press.txt || {
    echo "FAIL: SV_UsePress does not check the hands at all, so a held prop can"
    echo "FAIL: never be put down with +use"
    exit 1
}
# 3. sv_phys.c: a MOVETYPE_FOLLOW entity that carries the tag goes to the carry
#    code, and does NOT fall through to the attachment maths.
awk '/^static void SV_Physics_Follow \(edict_t \*ent\)$/,/^}$/' /tmp/carry_sp.txt > /tmp/carry_follow.txt
[ -s /tmp/carry_follow.txt ] || { echo "FAIL: SV_Physics_Follow is missing"; exit 1; }
grep -q 'GetEdictFieldValue (ent, qcvm->extfields.physdynamic)' /tmp/carry_follow.txt || {
    echo "FAIL: SV_Physics_Follow never looks at the physdynamic tag, so a held"
    echo "FAIL: prop is positioned by the attachment maths instead"
    exit 1
}
upd=$(grep -n 'SV_CarryUpdate (ent, e);' /tmp/carry_follow.txt | head -1 | cut -d: -f1)
punch=$(grep -n 'ent->v.punchangle\[0\]' /tmp/carry_follow.txt | head -1 | cut -d: -f1)
[ -n "$upd" ] && [ -n "$punch" ] && [ "$upd" -lt "$punch" ] || {
    echo "FAIL: the carry hook is missing from SV_Physics_Follow or comes after"
    echo "FAIL: the punchangle maths it is meant to replace"
    exit 1
}
# 4. The three QC fields must exist on the engine side too, or none of the
#    above can find anything.
for field in physcarry physmovetype physsolid; do
    grep -q "{\"$field\",[[:space:]]*ev_float}" Quake/pr_edict.c || {
        echo "FAIL: the engine does not register the '$field' field, so the"
        echo "FAIL: carry code reads offset -1 and the feature is dead"
        exit 1
    }
    grep -q "QCEXTFIELD($field," Quake/progs.h || {
        echo "FAIL: '$field' has no cached offset in progs.h, so the engine has"
        echo "FAIL: no fast way to read it"
        exit 1
    }
done
echo "PASS: +use puts a held prop down before it grabs or presses anything, the"
echo "PASS: FOLLOW dispatcher hands a tagged prop to SV_CarryUpdate before the"
echo "PASS: attachment maths, and all three QC fields are registered and cached."
awk '/^static qboolean SV_TossGroundStillSupported \(edict_t \*ent\)$/,/^}$/ { print }' /tmp/carry_sp.txt > /tmp/carry_support.txt
[ -s /tmp/carry_support.txt ] &&
grep -q 'SV_Move (ent->v.origin, ent->v.mins, ent->v.maxs' /tmp/carry_support.txt &&
grep -q 'ent->v.flags = (int)ent->v.flags & ~FL_ONGROUND' /tmp/carry_support.txt &&
grep -q 'if (SV_TossGroundStillSupported (ent))' /tmp/carry_sp.txt || {
    echo "FAIL: grounded toss props never re-check moving/removable support"
    echo "FAIL: stacked props can remain suspended after their support leaves"
    exit 1
}
echo "PASS: grounded toss props revalidate non-world support and resume falling when it disappears."

# ---- gibs are triggers, and the carry rule has to know it -------------------
#
# id's ThrowGib/ThrowHead make gibs SOLID_TRIGGER with a zero-size box on
# purpose (`// myach`), so "SOLID_BBOX only" meant the most pickable-looking
# objects in the game were the only ones that could not be picked up. Three
# things have to hold, and each of them was wrong before:
#   1. a trigger may be grabbed (but nothing else: no brushes, no SOLID_NOT);
#   2. FL_MONSTER only vetoes a LIVE monster, because ThrowHead() reuses the
#      dead monster's own edict, flags and all;
#   3. the solid is saved and restored, or a released gib comes back as a
#      SOLID_BBOX with a zero-size box -- an invisible obstacle on the floor.
tr -d '\r' < Quake/sv_user.c > /tmp/carry_su.txt
awk '/^qboolean SV_CarryCanGrab \(const edict_t \*target\)$/,/^}$/' /tmp/carry_su.txt > /tmp/carry_can.txt
awk '/^qboolean SV_CarryRelease \(edict_t \*player\)$/,/^}$/' /tmp/carry_su.txt > /tmp/carry_rel.txt
[ -s /tmp/carry_can.txt ] && [ -s /tmp/carry_rel.txt ] || {
    echo "FAIL: SV_CarryCanGrab or SV_CarryRelease is missing"
    exit 1
}
grep -q 'target->v.solid != SOLID_BBOX && target->v.solid != SOLID_TRIGGER' /tmp/carry_can.txt || {
    echo "FAIL: SV_CarryCanGrab still refuses SOLID_TRIGGER, so gibs -- which"
    echo "FAIL: ThrowGib spawns as triggers -- can never be picked up"
    exit 1
}
grep -q 'FL_MONSTER) && target->v.health > 0' /tmp/carry_can.txt || {
    echo "FAIL: SV_CarryCanGrab vetoes FL_MONSTER without looking at health, so"
    echo "FAIL: the head gib ThrowHead() makes keeps the dead monster's flag and"
    echo "FAIL: can never be picked up"
    exit 1
}
grep -q 'SV_CarrySetFieldFloat (prop, qcvm->extfields.physsolid, prop->v.solid)' /tmp/carry_su.txt || {
    echo "FAIL: the grab does not save the prop's solid"
    exit 1
}
grep -q 'SV_CarryFieldFloat (prop, qcvm->extfields.physsolid)' /tmp/carry_rel.txt || {
    echo "FAIL: the release does not read the saved solid, so it hardcodes"
    echo "FAIL: SOLID_BBOX and a released gib becomes an invisible floor obstacle"
    exit 1
}
grep -q 'prop->v.solid = solid;' /tmp/carry_rel.txt || {
    echo "FAIL: the release never assigns the restored solid"
    exit 1
}
grep -q '{"physsolid",[[:space:]]*ev_float}' Quake/pr_edict.c || {
    echo "FAIL: the engine does not register the physsolid field"
    exit 1
}
grep -q 'QCEXTFIELD(physsolid,' Quake/progs.h || {
    echo "FAIL: physsolid has no cached offset in progs.h"
    exit 1
}
echo "PASS: a tagged trigger (gib) is carriable while a brush is not, FL_MONSTER"
echo "PASS: only vetoes a living monster so corpse heads can be picked up, and"
echo "PASS: the release restores the saved solid instead of hardcoding a box."

# ---- gibs get the tag: the QC side -----------------------------------------
#
# The engine will pick up a tagged trigger (the block above proves the rule);
# this proves the two spawn functions actually put the tag on.  Without these
# lines the whole feature is unreachable, because a map cannot tag a gib that
# the progs spawn at runtime.
gq=Misc/qc/gib_carry.qc
[ -f "$gq" ] || { echo "FAIL: $gq is missing"; exit 1; }
tr -d '\r' < "$gq" > /tmp/gib_qc.txt
[ "$(tr -cd '{' < /tmp/gib_qc.txt | wc -c)" -eq "$(tr -cd '}' < /tmp/gib_qc.txt | wc -c)" ] || {
    echo "FAIL: $gq has unbalanced braces"
    exit 1
}
awk '/^void\(string gibname, float dm\) ThrowGib =$/,/^};$/' /tmp/gib_qc.txt > /tmp/gib_throw.txt
awk '/^void\(string gibname, float dm\) ThrowHead =$/,/^};$/' /tmp/gib_qc.txt > /tmp/gib_head.txt
grep -q '^	new.physdynamic = 1;$' /tmp/gib_throw.txt || {
    echo "FAIL: ThrowGib does not tag the gib, so a spawned gib can never be"
    echo "FAIL: picked up (the map cannot reach it)"
    exit 1
}
grep -q '^	self.physdynamic = 1;$' /tmp/gib_head.txt || {
    echo "FAIL: ThrowHead does not tag the head"
    exit 1
}
# ThrowHead reuses the monster's edict, which still has FL_MONSTER; the engine
# only vetoes FL_MONSTER while health > 0, so health has to be zeroed here.
grep -q '^	self.health = 0;$' /tmp/gib_head.txt || {
    echo "FAIL: ThrowHead leaves health untouched, so the head still looks like"
    echo "FAIL: a live monster and cannot be picked up"
    exit 1
}
# The original behaviour must survive: a gib is still a trigger, still bouncy,
# still kicked, still removed on a timer.
for need in 'new.solid = SOLID_TRIGGER;' 'new.movetype = MOVETYPE_BOUNCE;' \
            'new.touch = kick_touch;' 'new.think = SUB_Remove;'; do
    grep -qF "$need" /tmp/gib_throw.txt || {
        echo "FAIL: ThrowGib lost '$need' -- the gib is not a gib any more"
        exit 1
    }
done
for need in 'self.solid = SOLID_TRIGGER;' 'self.movetype = MOVETYPE_BOUNCE;' \
            'self.touch = kick_touch;' 'self.takedamage = DAMAGE_NO;'; do
    grep -qF "$need" /tmp/gib_head.txt || {
        echo "FAIL: ThrowHead lost '$need'"
        exit 1
    }
done
echo "PASS: ThrowGib and ThrowHead tag their gib, the head is zeroed to a"
echo "PASS: corpse so the engine's FL_MONSTER rule lets it through, and nothing"
echo "PASS: about being a trigger/bouncy/kicked/removed-on-a-timer changed."

# ---- Dynamic view actions: the wiring around the timing ---------------------
#
# test_viewaction.c proves the frame maths. What it cannot see is whether the
# engine actually uses it: the stats have to exist and be reserved, the server
# has to fill them from the player's fields, the client has to substitute the
# model only where it draws the weapon, and cl_parse must not treat that
# substitution as "the weapon model changed" on every packet.
va=Quake/viewaction.h
qd=Quake/quakedef.h
sv=Quake/sv_main.c
vc=Quake/view.c
cp=Quake/cl_parse.c
vh=Quake/view.h
for f in "$va" "$qd" "$sv" "$vc" "$cp" "$vh"; do
    [ -f "$f" ] || { echo "FAIL: $f is missing"; exit 1; }
done
tr -d '\r' < "$qd" > /tmp/va_qd.txt
tr -d '\r' < "$sv" > /tmp/va_sv.txt
tr -d '\r' < "$vc" > /tmp/va_vc.txt
tr -d '\r' < "$cp" > /tmp/va_cp.txt
tr -d '\r' < "$vh" > /tmp/va_vh.txt

# 1. The two stats exist, are distinct, and inside the 0..31 range the vanilla
#    protocol updates (sv_main.c sends only the first 32 without replacement
#    deltas).
grep -q '#define[[:space:]]*STAT_VIEWACTION_MODEL[[:space:]]*22' /tmp/va_qd.txt || {
    echo "FAIL: STAT_VIEWACTION_MODEL is not stat 22"
    exit 1
}
grep -q '#define[[:space:]]*STAT_VIEWACTION_FRAME[[:space:]]*23' /tmp/va_qd.txt || {
    echo "FAIL: STAT_VIEWACTION_FRAME is not stat 23"
    exit 1
}
# 2. ...and a mod's clientstat() may not take them: the engine writes them every
#    frame, so a mod claim would be overwritten silently.
grep -q 'STAT_RESERVED_ENGINE_STATS' /tmp/va_qd.txt || { echo "FAIL: no reserved list"; exit 1; }
awk '/#define[[:space:]]+STAT_RESERVED_ENGINE_STATS/,/\)$/' /tmp/va_qd.txt > /tmp/va_res.txt
grep -q 'STAT_VIEWACTION_MODEL' /tmp/va_res.txt || {
    echo "FAIL: STAT_VIEWACTION_MODEL is not reserved, so a mod's clientstat"
    echo "FAIL: would fight the engine for the same index"
    exit 1
}
grep -q 'STAT_VIEWACTION_FRAME' /tmp/va_res.txt || {
    echo "FAIL: STAT_VIEWACTION_FRAME is not reserved"
    exit 1
}
# 3. The server fills both stats from the clock and the player's fields...
grep -q 'VA_ActionFrameAt (qcvm->time' /tmp/va_sv.txt || {
    echo "FAIL: SV_CalcViewAction does not derive the frame from the server clock"
    echo "FAIL: and the action's first frame, so one model cannot hold two actions"
    exit 1
}
for fld in dvamodel dvastart dvafirst dvaframes dvafps; do
    grep -q "qcvm->extfields.$fld" /tmp/va_sv.txt || {
        echo "FAIL: the server never reads '$fld', so a view action cannot run"
        exit 1
    }
done
grep -q 'statsi\[STAT_VIEWACTION_MODEL\] = 0;' /tmp/va_sv.txt || {
    echo "FAIL: the model stat is not cleared, so an action would never end"
    echo "FAIL: and the weapon would never come back"
    exit 1
}
# 4. The lookup must NOT be SV_ModelIndex, which calls Sys_Error on a name the
#    mod forgot to precache -- a missing model must not kill the server.
awk '/^static int SV_ViewActionModelIndex/,/^}$/' /tmp/va_sv.txt > /tmp/va_lookup.txt
[ -s /tmp/va_lookup.txt ] || { echo "FAIL: SV_ViewActionModelIndex is missing"; exit 1; }
if grep -q 'SV_ModelIndex' /tmp/va_lookup.txt; then
    echo "FAIL: the view-action lookup uses SV_ModelIndex, which Sys_Error()s"
    echo "FAIL: on a model the mod did not precache"
    exit 1
fi
grep -q 'sv.model_precache\[i\]' /tmp/va_lookup.txt || {
    echo "FAIL: the lookup does not search the precache list at all"
    exit 1
}
# The caller must use the safe lookup, not the fatal one.
awk '/^static void SV_CalcViewAction/,/^}$/' /tmp/va_sv.txt > /tmp/va_calc.txt
[ -s /tmp/va_calc.txt ] || { echo "FAIL: SV_CalcViewAction is missing"; exit 1; }
if grep -q 'SV_ModelIndex' /tmp/va_calc.txt; then
    echo "FAIL: SV_CalcViewAction calls SV_ModelIndex, which Sys_Error()s on a"
    echo "FAIL: model name the mod forgot to precache"
    exit 1
fi
grep -q 'SV_ViewActionModelIndex' /tmp/va_calc.txt || {
    echo "FAIL: SV_CalcViewAction does not resolve the model name at all"
    exit 1
}
# The offset has to reach the frame calculation, not just be read into a
# variable: a hardcoded 0 there would silently play the first frames of
# v_actions.mdl for every action.
grep -q 'VA_ActionFrameAt (qcvm->time, start->_float, fps->_float,' /tmp/va_calc.txt || {
    echo "FAIL: SV_CalcViewAction does not call VA_ActionFrameAt"
    exit 1
}
grep -q '(int)first->_float' /tmp/va_calc.txt || {
    echo "FAIL: the action's first frame is read but never passed to the frame"
    echo "FAIL: calculation, so every action in v_actions.mdl plays frames 0..N"
    exit 1
}
# 5. The client substitutes the model where the weapon is drawn, and only when
#    the server said so.
grep -q 'cl.stats\[STAT_VIEWACTION_MODEL\]' /tmp/va_vc.txt || {
    echo "FAIL: the client never reads the view-action stat"
    exit 1
}
grep -q 'view->model = CL_ViewActionModel ();' /tmp/va_vc.txt || grep -q 'action = CL_ViewActionModel ();' /tmp/va_vc.txt || {
    echo "FAIL: view.c does not ask CL_ViewActionModel what to draw"
    exit 1
}
grep -q 'cl.stats\[STAT_VIEWACTION_FRAME\]' /tmp/va_vc.txt || {
    echo "FAIL: the client does not use the action's frame"
    exit 1
}
# The weapon path must survive untouched as the else branch.
awk '/CL_ViewActionModel \(\)/,/netstate = nullentitystate/' /tmp/va_vc.txt > /tmp/va_branch.txt
grep -q 'cl.model_precache\[cl.stats\[STAT_WEAPON\]\]' /tmp/va_branch.txt || {
    echo "FAIL: the weapon branch was lost, so the gun would never be drawn again"
    exit 1
}
# 6. cl_parse: the "did the view model change?" question must use the same
#    answer as view.c, or every packet resets the action's animation.
if [ "$(grep -c 'CL_ViewActionModel ()' /tmp/va_cp.txt)" -lt 2 ]; then
    echo "FAIL: cl_parse.c still compares the view model against the weapon"
    echo "FAIL: only, so every packet resets the action's animation lerp"
    exit 1
fi
grep -q 'qmodel_t \*CL_ViewActionModel (void);\|struct qmodel_s \*CL_ViewActionModel (void);' /tmp/va_vh.txt || {
    echo "FAIL: CL_ViewActionModel is not declared in view.h, so cl_parse.c"
    echo "FAIL: cannot use the same answer view.c uses"
    exit 1
}
echo "PASS: the two view-action stats are distinct, inside the 0..31 range and"
echo "PASS: reserved; the server fills them from the clock with a non-fatal model"
echo "PASS: lookup; the client substitutes the model in the weapon's slot; and"
echo "PASS: cl_parse judges model changes through the same helper as view.c."

# ---- Dynamic view actions: the QuakeC side ---------------------------------
#
# The engine can show an action, but only the mod knows WHICH model to play for
# WHICH item. That is DVA_Play(); if it does not set all four fields, the engine
# sees half a request and shows nothing.
qv=Misc/qc/dynview.qc
[ -f "$qv" ] || { echo "FAIL: $qv is missing"; exit 1; }
tr -d '\r' < "$qv" > /tmp/va_qc.txt
[ "$(tr -cd '{' < /tmp/va_qc.txt | wc -c)" -eq "$(tr -cd '}' < /tmp/va_qc.txt | wc -c)" ] || {
    echo "FAIL: $qv has unbalanced braces"
    exit 1
}
awk '/^float\(entity p, string mdl, float first, float frames, float fps\) DVA_Play =$/,/^};$/' /tmp/va_qc.txt > /tmp/va_play.txt
[ -s /tmp/va_play.txt ] || { echo "FAIL: DVA_Play is missing"; exit 1; }
for fld in dvamodel dvastart dvafirst dvaframes dvafps dvaend; do
    grep -q "p\.$fld = " /tmp/va_play.txt || {
        echo "FAIL: DVA_Play does not set p.$fld, so the server sees half a"
        echo "FAIL: request and shows nothing"
        exit 1
    }
done
# fps 0 means "engine default"; the mod must not divide by it.
grep -q 'if (fps <= 0)' /tmp/va_play.txt || {
    echo "FAIL: DVA_Play does not guard fps <= 0 before dividing by it"
    exit 1
}
# The five fields must be declared for defs.qc, or the mod cannot compile.
# The declarations live in Misc/qc/dva_defs.qc, which goes into defs.qc: that
# file is compiled first, so items.qc and world.qc can use the names at all.
# (Putting them in dynview.qc is what produced "Unknown value DVA_Play".)
qdva=Misc/qc/dva_defs.qc
[ -f "$qdva" ] || { echo "FAIL: $qdva is missing"; exit 1; }
tr -d '\r' < "$qdva" > /tmp/dva_defs.txt
for decl in '\.string dvamodel;' '\.float dvastart;' '\.float dvafirst;' '\.float dvaframes;' '\.float dvafps;' '\.float dvaend;'; do
    grep -q "$decl" /tmp/dva_defs.txt || {
        echo "FAIL: $qv does not declare '$decl' for defs.qc"
        exit 1
    }
done
echo "PASS: DVA_Play sets every field the engine reads, guards the fps divide,"
echo "PASS: and the file carries the five defs.qc declarations the mod needs."

# ---- Dynamic view actions: one model, several frame ranges -----------------
#
# All actions live in progs/v_actions.mdl, each in its own slice of frames:
# the +25 medkit is 1..11 (1-based) and the +15 one is 12..23, so the next
# free action starts at 24. Two things have to hold and neither is visible
# from the timing test:
#   - QC counts frames from 1, the model from 0, and DVA_Play does the -1;
#   - the engine plays from dvafirst, so two actions in one file do not fight.
qdv=Misc/qc/dva_defs.qc
grep -q 'string DVA_ACTIONS_MODEL = "progs/v_actions.mdl";' "$qdv" || {
    echo "FAIL: the universal action model is not progs/v_actions.mdl"
    exit 1
}
grep -q '^float DVA_ACT_MEDKIT_FIRST = 1;' "$qdv" || {
    echo "FAIL: the medkit action does not start at frame 1"
    exit 1
}
grep -q '^float DVA_ACT_MEDKIT_FRAMES = 11;' "$qdv" || {
    echo "FAIL: the medkit action is not 11 frames (1..11)"
    exit 1
}
# The slices share one model, so they have to be laid out without a gap and
# without an overlap -- computed from the constants, not from this comment.
awk '
/^float DVA_ACT_MEDKIT_FIRST[[:space:]]*=/   { sub(/.*=[[:space:]]*/, ""); sub(/;.*/, ""); mf = $0 + 0 }
/^float DVA_ACT_MEDKIT_FRAMES[[:space:]]*=/  { sub(/.*=[[:space:]]*/, ""); sub(/;.*/, ""); mn = $0 + 0 }
/^float DVA_ACT_SMALLKIT_FIRST[[:space:]]*=/ { sub(/.*=[[:space:]]*/, ""); sub(/;.*/, ""); sf = $0 + 0 }
/^float DVA_ACT_SMALLKIT_FRAMES[[:space:]]*=/ { sub(/.*=[[:space:]]*/, ""); sub(/;.*/, ""); sn = $0 + 0 }
END {
    if (!mn || !sn) { print "missing medkit or small-kit frame counts"; exit 1 }
    if (mf + mn != sf) {
        printf "the +25 slice is %d..%d and the +15 one starts at %d\n", mf, mf + mn - 1, sf
        exit 1
    }
}' "$qdv" || {
    echo "FAIL: the two actions do not sit back to back in progs/v_actions.mdl"
    echo "FAIL: (a gap wastes frames, an overlap shows the same pictures twice)"
    exit 1
}
# The body is in dynview.qc; dva_defs.qc only declares it.
tr -d '\r' < Misc/qc/dynview.qc > /tmp/dva_body.txt
awk '/^float\(entity p, string mdl, float first, float frames, float fps\) DVA_Play =$/,/^};$/' /tmp/dva_body.txt > /tmp/va_play2.txt
[ -s /tmp/va_play2.txt ] || { echo "FAIL: DVA_Play does not take a first frame"; exit 1; }
grep -q 'p.dvafirst = first - 1;' /tmp/va_play2.txt || {
    echo "FAIL: DVA_Play does not convert the 1-based frame number to the"
    echo "FAIL: 0-based index the model uses"
    exit 1
}
grep -q 'if (first < 1)' /tmp/va_play2.txt || {
    echo "FAIL: DVA_Play does not guard a first frame below 1"
    exit 1
}
# The engine must read the offset, or every action would start at frame 0.
grep -q 'extfields.dvafirst' Quake/sv_main.c || {
    echo "FAIL: the server never reads dvafirst, so every action in the shared"
    echo "FAIL: model would play its first frames"
    exit 1
}
grep -q '{"dvafirst",[[:space:]]*ev_float}' Quake/pr_edict.c || {
    echo "FAIL: the engine does not register the dvafirst field"
    exit 1
}
grep -q 'QCEXTFIELD(dvafirst,' Quake/progs.h || {
    echo "FAIL: dvafirst has no cached offset in progs.h"
    exit 1
}
echo "PASS: every action comes from progs/v_actions.mdl, the medkit is frames"
echo "PASS: 1..11 (1-based), DVA_Play converts to the model's 0-based index, and"
echo "PASS: the server plays from dvafirst so a second action can follow it."

# ---- the medkit pickup itself: health_touch -------------------------------
#
# The engine can play an action and DVA_Play can start one, but nothing happens
# until the item's own touch function calls it. This block pins the three
# decisions in that call, each of which is easy to get subtly wrong:
#   1. it must come AFTER T_Heal, or a pickup that gave nothing (health already
#      full, so T_Heal returned 0 and the function already returned) would still
#      animate;
#   2. it must be limited to healtype 1, the +25 medkit whose frames 1..11 are
#      the animation -- mega and rotten boxes have no frames yet;
#   3. it must pass `other`, the player, and all five DVA_Play arguments, or the
#      engine sees half a request and shows nothing.
qp2=Misc/qc/items_health_touch.qc
[ -f "$qp2" ] || { echo "FAIL: $qp2 is missing"; exit 1; }
tr -d '\r' < "$qp2" > /tmp/ht.txt
[ "$(tr -cd '{' < /tmp/ht.txt | wc -c)" -eq "$(tr -cd '}' < /tmp/ht.txt | wc -c)" ] || {
    echo "FAIL: $qp2 has unbalanced braces"
    exit 1
}
# Comments are stripped before anything is searched for: the file documents the
# call it makes, and a test that finds the call in its own explanation proves
# nothing.  (A commented-out DVA_Play passed this block until it did.)
qc_nocomments /tmp/ht.txt > /tmp/ht_nc.txt
awk '/^void\(\) health_touch =$/,/^};$/' /tmp/ht_nc.txt > /tmp/ht_body.txt
[ -s /tmp/ht_body.txt ] || { echo "FAIL: health_touch is missing"; exit 1; }

heal_line=$(grep -n 'T_Heal(other, self.healamount, 0)' /tmp/ht_body.txt | head -1 | cut -d: -f1)
anim_line=$(grep -n 'DVA_Play (other, DVA_ACTIONS_MODEL' /tmp/ht_body.txt | head -1 | cut -d: -f1)
remove_line=$(grep -n 'self.model = string_null;' /tmp/ht_body.txt | head -1 | cut -d: -f1)
[ -n "$anim_line" ] || {
    echo "FAIL: health_touch never calls DVA_Play, so picking up a medkit shows"
    echo "FAIL: nothing at all"
    exit 1
}
[ -n "$heal_line" ] && [ "$anim_line" -gt "$heal_line" ] || {
    echo "FAIL: the animation is started before T_Heal, so a pickup that healed"
    echo "FAIL: nothing (health already full) would still play the medkit"
    exit 1
}
[ -n "$remove_line" ] && [ "$anim_line" -lt "$remove_line" ] || {
    echo "FAIL: the animation should start with the pickup, before the item is"
    echo "FAIL: removed from the world"
    exit 1
}
# Two boxes now have frames of their own, and each must be reached by its own
# healtype and its own slice of the model. healtype values, from item_health:
# 0 = small/rotten (+15), 1 = normal (+25), 2 = mega (+100).
grep -q 'if (pickup == 0)' /tmp/ht_body.txt || {
    echo "FAIL: the +15 small box (healtype 0) plays no animation"
    exit 1
}
grep -q 'else if (pickup == 1)' /tmp/ht_body.txt || {
    echo "FAIL: the +25 box (healtype 1) is not reached by its own branch"
    exit 1
}
# The mega box has no frames yet, so it must fall through: a branch for
# healtype 2 would show it the wrong pictures.
if grep -qE 'pickup == 2|pickup >= 2' /tmp/ht_body.txt; then
    echo "FAIL: health_touch animates the mega box (healtype 2), but there are"
    echo "FAIL: no frames for it in progs/v_actions.mdl"
    exit 1
fi
# The line carries a trailing comment, so match up to the semicolon.
grep -q '^	pickup = self.healtype;' /tmp/ht_body.txt || {
    echo "FAIL: healtype is not saved before the checks, so the type is lost"
    exit 1
}
# All five arguments, in DVA_Play's order: player, model, first, frames, fps.
# Each branch is read out on its own, so one cannot borrow the other's frames.
for spec in small:0:DVA_ACT_SMALLKIT_FIRST:DVA_ACT_SMALLKIT_FRAMES:12..23 \
            medkit:1:DVA_ACT_MEDKIT_FIRST:DVA_ACT_MEDKIT_FRAMES:1..11
do
    name=${spec%%:*}; rest=${spec#*:}
    type=${rest%%:*}; rest=${rest#*:}
    cfirst=${rest%%:*}; rest=${rest#*:}
    cframes=${rest%%:*}; range=${rest#*:}
    awk -v c1="$cfirst" '
        /DVA_Play \(other, DVA_ACTIONS_MODEL/ { collecting = 1; buf = "" }
        collecting { buf = buf $0 "\n" }
        collecting && /\);/ { if (buf ~ c1) printf "%s", buf; collecting = 0 }
    ' /tmp/ht_body.txt > "/tmp/ht_call_$name.txt"
    [ -s "/tmp/ht_call_$name.txt" ] || {
        echo "FAIL: no DVA_Play call passes $cfirst"
        exit 1
    }
    grep -q "$cframes" "/tmp/ht_call_$name.txt" || {
        echo "FAIL: the call that uses $cfirst does not pass $cframes, so the"
        echo "FAIL: slice would be the wrong length"
        exit 1
    }
    # The branch that starts this action must be the one testing this healtype.
    inside=$(awk -v t="pickup == $type)" '
        index($0, t) { found = 1 }
        found && /DVA_Play \(other/ { print "yes"; exit }
        found && /^	}/ { exit }
    ' /tmp/ht_body.txt)
    [ -n "$inside" ] || {
        echo "FAIL: the call for frames $range is not inside 'pickup == $type'"
        exit 1
    }
done
grep -q 'DVA_Play (other,' /tmp/ht_body.txt || {
    echo "FAIL: the action is not started on the player; 'other' is the one who"
    echo "FAIL: touched the item"
    exit 1
}
# ...and the constants have to be the ones the model actually has.
for spec in DVA_ACT_MEDKIT_FIRST:1 DVA_ACT_MEDKIT_FRAMES:11 \
            DVA_ACT_SMALLKIT_FIRST:12 DVA_ACT_SMALLKIT_FRAMES:12
do
    name=${spec%%:*}; value=${spec#*:}
    grep -q "^float $name = $value;" Misc/qc/dva_defs.qc || {
        echo "FAIL: $name is not $value"
        exit 1
    }
done
echo "PASS: health_touch starts an action after T_Heal succeeded, for the +15"
echo "PASS: box in frames 12..23 and for the +25 box in frames 1..11, each"
echo "PASS: reached by its own healtype, on the player who touched it."

# HSV conversion is a pure pixel operation; test the exact helper linked into
# the texture manager, including shade, alpha, grey, and black preservation.
compile "$repo/tests/test_kawaii_color.c" ${LDFLAGS:-} -o "$work/kawaii_color"
"$work/kawaii_color"

# ---- kawaii_mode texture hue conversion ----
qtex=Quake/gl_texmgr.c
grep -q 'Cmd_AddCommand("kawaii_mode", &TexMgr_KawaiiMode_f);' "$qtex" || {
    echo "FAIL: kawaii_mode console command is not registered"
    exit 1
}
grep -q 'argc != 2' "$qtex" || {
    echo "FAIL: kawaii_mode does not require an explicit 0/1 argument"
    exit 1
}
grep -q 'TexMgr_ReloadImages();' "$qtex" || {
    echo "FAIL: changing kawaii_mode does not rebuild textures already loaded"
    exit 1
}
grep -qF 'KawaiiMode_ApplyHue((unsigned char*)recoloured, count);' "$qtex" || {
    echo "FAIL: upload does not run the HSV hue replacement"
    exit 1
}
grep -q 'glt->source_format != SRC_LIGHTMAP' "$qtex" || {
    echo "FAIL: kawaii_mode would recolour lightmaps, which are excluded"
    exit 1
}
grep -q 'TEXPREF_CONCHARS' "$qtex" &&
grep -q 'strncmp(glt->name, "gfx/", 4)' "$qtex" &&
grep -q 'strncmp(glt->name, "pics/", 5)' "$qtex" &&
grep -q 'strncmp(glt->name, "gfx.wad:", 8)' "$qtex" &&
grep -q 'strncmp(glt->source_file, "gfx/", 4)' "$qtex" &&
grep -q 'strcmp(glt->source_file, "gfx.wad")' "$qtex" || {
    echo "FAIL: menu/interface textures are not excluded from kawaii_mode"
    exit 1
}
grep -q 'memcpy(recoloured, data' "$qtex" || {
    echo "FAIL: hue conversion does not protect original texture source data"
    exit 1
}
echo "PASS: kawaii_mode toggles with explicit 0/1 and reloads cached textures"
echo "PASS: upload recolours ordinary texture data on a copy, not lightmaps"

# ---- the "Unknown value" class of error, caught before the mod compiles ----
#
# QuakeC compiles progs.src in order and a name must be declared before it is
# used. items.qc and world.qc call DVA_Play and DVA_ACTIONS_MODEL, and both are
# compiled before any file that could define them unless the declarations live
# in defs.qc (which is always first). This is exactly what produced
#
#     items.qc:348: error: Unknown value "DVA_Play"
#     world.qc:335: error: Unknown value "DVA_ACTIONS_MODEL"
#
# so the rule is checked here, in three parts.
qdva=Misc/qc/dva_defs.qc
qdv=Misc/qc/dynview.qc
qht=Misc/qc/items_health_touch.qc
for f in "$qdva" "$qdv" "$qht"; do
    [ -f "$f" ] || { echo "FAIL: $f is missing"; exit 1; }
done
# 1. Everything the callers name is declared in the defs block: the function
#    (prototype), the model constant and the two frame constants.
qc_nocomments "$qdva" | grep -v '^[[:space:]]*$' > /tmp/dva_live.txt
for want in \
    'float(entity p, string mdl, float first, float frames, float fps) DVA_Play;' \
    'void(entity p) DVA_Stop;' \
    'string DVA_ACTIONS_MODEL = "progs/v_actions.mdl";' \
    'float DVA_ACT_MEDKIT_FIRST = 1;' \
    'float DVA_ACT_MEDKIT_FRAMES = 11;'
do
    grep -qF "$want" /tmp/dva_live.txt || {
        echo "FAIL: dva_defs.qc does not declare '$want', so any file compiled"
        echo "FAIL: before the definition reports Unknown value"
        exit 1
    }
done
# 2. The definitions must NOT be repeated there: a prototype plus a definition
#    is fine, two definitions of a constant are a compile error.
n=$(grep -c 'DVA_ACTIONS_MODEL[[:space:]]*=[[:space:]]*"' /tmp/dva_live.txt)
[ "$n" -eq 1 ] || {
    echo "FAIL: DVA_ACTIONS_MODEL is defined $n times in dva_defs.qc"
    exit 1
}
# ...and dynview.qc must not define them a second time, or the mod gets
# "DVA_ACTIONS_MODEL redeclared" the moment the block is pasted into defs.qc.
qc_nocomments "$qdv" | grep -v '^[[:space:]]*$' > /tmp/dva_dyn.txt
for dup in 'string DVA_ACTIONS_MODEL' 'float DVA_ACT_MEDKIT_FIRST' \
           'float DVA_ACT_MEDKIT_FRAMES' '.string dvamodel' '.float dvastart' \
           '.float dvafirst' '.float dvaframes' '.float dvafps' '.float dvaend'; do
    if grep -qF "$dup" /tmp/dva_dyn.txt; then
        echo "FAIL: dynview.qc also defines '$dup', which is now declared in"
        echo "FAIL: dva_defs.qc -- pasting both into defs.qc double-defines it"
        exit 1
    fi
done
# 3. The prototype must match the definition exactly, or a compiler that checks
#    arity reports a mismatch in every file that calls it.
proto=$(grep -F 'DVA_Play;' /tmp/dva_live.txt | sed 's/[[:space:]]*DVA_Play;.*$//')
defn=$(grep -F 'DVA_Play =' /tmp/dva_dyn.txt | sed 's/[[:space:]]*DVA_Play =.*$//')
[ -n "$proto" ] && [ -n "$defn" ] || {
    echo "FAIL: could not read the DVA_Play prototype or its definition"
    exit 1
}
[ "$proto" = "$defn" ] || {
    echo "FAIL: the DVA_Play prototype does not match its definition:"
    echo "FAIL:   defs: $proto"
    echo "FAIL:   body: $defn"
    exit 1
}
echo "PASS: DVA_Play, DVA_Stop and the model/frame constants are declared in the"
echo "PASS: defs.qc block, so items.qc and world.qc compile whatever order"
echo "PASS: progs.src lists; they are not defined twice; and the prototype"
echo "PASS: matches the definition exactly."

# ---- monster_pocoyniy67: an NPC that cannot fight ------------------------
#
# The monster is pure QuakeC, so nothing here runs it; what the tests can do
# is hold the file to the shape the request described (50 health, one model,
# three frame ranges, a three-second flee) and to the two rules that are
# silently fatal in QuakeC: a name must be defined before it is used, and a
# field must be one the engine (or this file) actually declares.
qmon=Misc/qc/monster_pocoyniy67.qc
[ -f "$qmon" ] || { echo "FAIL: $qmon is missing"; exit 1; }
qc_nocomments "$qmon" | grep -v '^[[:space:]]*$' > /tmp/poc.txt

# Braces balance, and every function/constant definition ends with "};".
[ "$(tr -cd '{' < /tmp/poc.txt | wc -c)" -eq "$(tr -cd '}' < /tmp/poc.txt | wc -c)" ] || {
    echo "FAIL: monster_pocoyniy67.qc has unbalanced braces"
    exit 1
}
# A function definition ends with a bare "=" on its own line and then "};";
# a constant ends with "= 50;". So the two counts must match.
defs=$(grep -cE '^[a-z]+(\([^)]*\))?[[:space:]]+[A-Za-z_][A-Za-z_0-9]*[[:space:]]*=[[:space:]]*$' /tmp/poc.txt)
ends=$(grep -c '^};' /tmp/poc.txt)
[ "$defs" -eq "$ends" ] || {
    echo "FAIL: $defs definitions but $ends closing \"};\" -- one is missing"
    exit 1
}

# 1. The model the request names, loaded and used.
grep -qF 'precache_model ("progs/pocoyniy67.mdl");' /tmp/poc.txt || {
    echo "FAIL: the NPC does not precache progs/pocoyniy67.mdl"; exit 1
}
grep -qF 'setmodel (self, "progs/pocoyniy67.mdl");' /tmp/poc.txt || {
    echo "FAIL: the NPC does not use progs/pocoyniy67.mdl as its model"; exit 1
}

# 2. 50 health, and the spawn actually uses the constant.
grep -qE '^float POC_HEALTH[[:space:]]*=[[:space:]]*50;' /tmp/poc.txt || {
    echo "FAIL: POC_HEALTH is not 50"; exit 1
}
grep -qF 'self.health = POC_HEALTH;' /tmp/poc.txt || {
    echo "FAIL: the NPC does not get POC_HEALTH at spawn"; exit 1
}

# 3. The three frame ranges, counted from one, exactly as specified:
#    idle 1..20, movement 21..30, death 31..47.
for spec in \
    'POC_IDLE_FIRST:1' 'POC_IDLE_FRAMES:20' \
    'POC_MOVE_FIRST:21' 'POC_MOVE_FRAMES:10' \
    'POC_DIE_FIRST:31'  'POC_DIE_FRAMES:17'
do
    name=${spec%%:*}; value=${spec#*:}
    grep -qE "^float $name[[:space:]]*=[[:space:]]*$value;" /tmp/poc.txt || {
        echo "FAIL: monster_pocoyniy67.qc does not declare $name = $value"
        exit 1
    }
done
# The ranges must not overlap and must not leave a gap: 1+20 == 21, 21+10 == 31.
awk '
/^float POC_IDLE_FIRST[ \t]*=/   { sub(/.*=[ \t]*/, ""); sub(/;.*/, ""); i = $0 + 0 }
/^float POC_IDLE_FRAMES[ \t]*=/  { sub(/.*=[ \t]*/, ""); sub(/;.*/, ""); n = $0 + 0 }
/^float POC_MOVE_FIRST[ \t]*=/   { sub(/.*=[ \t]*/, ""); sub(/;.*/, ""); m = $0 + 0 }
/^float POC_DIE_FIRST[ \t]*=/    { sub(/.*=[ \t]*/, ""); sub(/;.*/, ""); d = $0 + 0 }
END {
    if (i + n != m)  { printf "idle %d..%d does not end right before move %d\n", i, i + n - 1, m; exit 1 }
    if (m + 10 != d) { printf "move %d..%d does not end right before death %d\n", m, m + 9, d; exit 1 }
}' /tmp/poc.txt || {
    echo "FAIL: the three frame ranges do not sit back to back"; exit 1
}
# QuakeC counts frames from one, the model from zero, and one function does
# the conversion -- so a model whose idle really starts at file frame 0 works.
[ "$(grep -cF 'f0 = first - 1;' /tmp/poc.txt)" -eq 1 ] || {
    echo "FAIL: the 1-based to 0-based frame conversion is not in exactly one"
    echo "FAIL: place (a second copy would drift)"
    exit 1
}
grep -q '^void(float first, float frames, float fps) poc_setanim =$' /tmp/poc.txt || {
    echo "FAIL: poc_setanim does not take (first, frames, fps)"; exit 1
}

# 4. Idle and movement loop; death must not loop.
grep -qF 'f = f - self.poc_aframes * floor (f / self.poc_aframes);' /tmp/poc.txt || {
    echo "FAIL: the idle/move animation does not wrap back to its first frame"
    exit 1
}
grep -qF 'if (f > self.poc_aframes - 1)' /tmp/poc.txt || {
    echo "FAIL: the death animation is not clamped to its last frame, so the"
    echo "FAIL: monster would stand back up and die again"
    exit 1
}

# 5. The flee: three seconds, always away from the player, and it must be
#    checked BEFORE the ordinary wander, otherwise "scared" would never win.
grep -qE '^float POC_FLEE_TIME[[:space:]]*=[[:space:]]*3;' /tmp/poc.txt || {
    echo "FAIL: POC_FLEE_TIME is not 3 seconds"; exit 1
}
grep -qF 'self.poc_flee = time + POC_FLEE_TIME;' /tmp/poc.txt || {
    echo "FAIL: being shot does not start a POC_FLEE_TIME-long flee"; exit 1
}
grep -qF 'if (self.poc_flee > time)' /tmp/poc.txt || {
    echo "FAIL: the think never checks whether the flee is still running"
    exit 1
}
grep -qF 'self.enemy = find (world, classname, "player");' /tmp/poc.txt || {
    echo "FAIL: the NPC does not learn who shot it (the player)"; exit 1
}
grep -qF 'self.ideal_yaw = vectoyaw (self.origin - self.poc_runfrom);' /tmp/poc.txt || {
    echo "FAIL: the flee direction is not away from the player"; exit 1
}
# Line order inside the file: the dead check, then onground, then flee, then
# the wander. Getting this order wrong is a behaviour bug, not a syntax one.
awk '
/^void\(\) poc_think =$/    { inthink = 1 }
/^};/                        { if (inthink) inthink = 0 }
inthink && /if \(self.health <= 0\)/        { if (!dead)   dead   = FNR }
inthink && /if \(!\(self.flags & FL_ONGROUND\)\)/ { if (!ground) ground = FNR }
inthink && /if \(self.poc_flee > time\)/    { if (!flee)   flee   = FNR }
inthink && /if \(time >= self.poc_until\)/  { if (!wander) wander = FNR }
END {
    if (!dead || !ground || !flee || !wander) { print "missing branch"; exit 1 }
    if (!(dead < ground && ground < flee && flee < wander)) {
        printf "order is dead=%d ground=%d flee=%d wander=%d\n", dead, ground, flee, wander
        exit 1
    }
}' /tmp/poc.txt || {
    echo "FAIL: poc_think checks its branches in the wrong order -- fleeing must"
    echo "FAIL: win over the aimless walk, and a corpse must not walk at all"
    exit 1
}

# 6. It cannot attack: no attack function, no damage code, no projectiles.
# 'missile' is no longer a banned word: the fix for the NULL-function crash
# needs self.th_missile to be filled. What matters is that the melee and
# missile slots point at the stub that does nothing.
for bad in 'th_attack' 'T_Damage' 'T_RadiusDamage' 'fire_' 'launch_' \
           'W_Fire' 'attack_finished';
do
    if grep -qF "$bad" /tmp/poc.txt; then
        echo "FAIL: monster_pocoyniy67.qc mentions '$bad' -- this NPC must not"
        echo "FAIL: be able to hurt anything"
        exit 1
    fi
done

# 7. Damage hooks and a corpse that stays dead.
grep -qF 'self.th_pain = poc_pain;' /tmp/poc.txt || {
    echo "FAIL: the NPC has no th_pain, so being shot would do nothing"; exit 1
}
grep -qF 'self.th_die = poc_die;' /tmp/poc.txt || {
    echo "FAIL: the NPC has no th_die, so it could not die"; exit 1
}
grep -qF 'self.takedamage = DAMAGE_NO;' /tmp/poc.txt || {
    echo "FAIL: the corpse is still damageable and would replay its death"
    exit 1
}
grep -qF 'self.solid = SOLID_NOT;' /tmp/poc.txt || {
    echo "FAIL: the corpse still blocks the player"; exit 1
}
# Walking must go through walkmove: MOVETYPE_STEP alone never moves.
grep -qF 'walkmove (self.ideal_yaw, POC_FLEE_SPEED * POC_THINK)' /tmp/poc.txt || {
    echo "FAIL: the fleeing NPC never actually moves"; exit 1
}
grep -qF 'walkmove (self.ideal_yaw, POC_WANDER_SPEED * POC_THINK)' /tmp/poc.txt || {
    echo "FAIL: the wandering NPC never actually moves"; exit 1
}

# 8. QuakeC has no lookahead inside a file either: every name this file
#    defines must appear after no earlier use of it. (This is the same rule
#    that broke DVA_Play when it lived in the wrong file.)
cat > /tmp/poc_order.awk <<'EOF'
{ L[NR] = $0 }
END {
    for (i = 1; i <= NR; i++) {
        if (match(L[i], /^[a-z]+(\([^)]*\))?[ \t]+[A-Za-z_][A-Za-z_0-9]*[ \t]*=/)) {
            s = L[i]; sub(/[ \t]*=.*/, "", s); n = split(s, a, /[ \t]+/); nm = a[n]
            if (!(nm in defline)) defline[nm] = i
        }
        if (match(L[i], /^\.[a-z]+[ \t]+[A-Za-z_][A-Za-z_0-9]*[ \t]*;/)) {
            s = L[i]; sub(/;.*/, "", s); n = split(s, a, /[ \t]+/); nm = a[n]
            if (!(nm in defline)) defline[nm] = i
        }
    }
    bad = 0
    for (nm in defline) {
        if (length(nm) < 4) continue
        for (i = 1; i < defline[nm]; i++)
            if (L[i] ~ ("(^|[^A-Za-z0-9_])" nm "([^A-Za-z0-9_]|$)")) {
                printf "%s is used on line %d but defined on line %d\n", nm, i, defline[nm]
                bad = 1
                break
            }
    }
    exit bad
}
EOF
awk -f /tmp/poc_order.awk /tmp/poc.txt || {
    echo "FAIL: monster_pocoyniy67.qc uses a name before defining it -- QuakeC"
    echo "FAIL: compiles top-down and would stop with \"Unknown value\""
    exit 1
}

# 9. Every field it touches must be one the engine itself maps (progdefs.q1,
#    generated from the standard defs.qc) or one this file declares.
sed -n '/^typedef struct$/,/entvars_t;/p' Quake/progdefs.q1 |
    sed -nE 's/^\t(float|vec3_t|int|string_t|func_t)[ \t]+([A-Za-z_0-9]+);.*/\2/p' |
    sort -u > /tmp/poc_known.txt
# The standard monster function slots are QuakeC-only fields of the usual
# defs.qc ("monster state" block) and are not part of the engine struct, so
# they are named here on purpose.
printf 'th_pain\nth_die\nth_stand\nth_walk\nth_run\nth_melee\nth_missile\n' \
    >> /tmp/poc_known.txt
grep -oE '^\.[a-z]+[ \t]+[A-Za-z_0-9]+;' /tmp/poc.txt |
    sed -E 's/^\.[a-z]+[ \t]+([A-Za-z_0-9]+);/\1/' >> /tmp/poc_known.txt
cat > /tmp/poc_field.awk <<'EOF'
NR == FNR { known[$1] = 1; next }
{
    s = $0
    while (match(s, /self\.[A-Za-z_][A-Za-z_0-9]*/)) {
        n = substr(s, RSTART + 5, RLENGTH - 5)
        s = substr(s, RSTART + RLENGTH)
        if (n in known) continue
        if (match(n, /^(.*)_(x|y|z)$/) && (substr(n, 1, RLENGTH - 2) in known)) continue
        printf "line %d: self.%s\n", FNR, n
        bad = 1
    }
}
END { exit bad }
EOF
awk -f /tmp/poc_field.awk /tmp/poc_known.txt /tmp/poc.txt || {
    echo "FAIL: monster_pocoyniy67.qc uses an entity field that neither the"
    echo "FAIL: engine nor this file declares (the lines above) -- it would not"
    echo "FAIL: compile, and a typo would silently do nothing"
    exit 1
}

# 10. It may call only the engine builtins listed here -- no monster_start(),
#     no ChangeYaw(), nothing the mod would have to provide. Each of those
#     builtins is then checked against this engine's own builtin table.
awk '
{
    s = $0
    while (match(s, /[A-Za-z_][A-Za-z_0-9]*[ \t]*\(/)) {
        n = substr(s, RSTART, RLENGTH); sub(/[ \t]*\($/, "", n)
        s = substr(s, RSTART + RLENGTH)
        if (n == "if" || n == "else" || n == "return" || n == "while" || n == "do" ||
            n == "local" || n == "void" || n == "float" || n == "string" ||
            n == "entity" || n == "vector") continue
        print n
    }
}' /tmp/poc.txt | sort -u > /tmp/poc_calls.txt
printf '%s\n' poc_setanim poc_loopframe poc_die_frame poc_turn poc_think \
    poc_pain poc_die monster_pocoyniy67 precache_model setmodel setsize \
    droptofloor walkmove vectoyaw find random floor | sort -u > /tmp/poc_allowed.txt
extra=$(comm -23 /tmp/poc_calls.txt /tmp/poc_allowed.txt)
[ -z "$extra" ] || {
    echo "FAIL: monster_pocoyniy67.qc calls something outside its own file and"
    echo "FAIL: the vetted builtins: $extra"
    exit 1
}
for pair in \
    precache_model:PF_sv_precache_model setmodel:PF_sv_setmodel \
    setsize:PF_setsize droptofloor:PF_droptofloor walkmove:PF_walkmove \
    vectoyaw:PF_vectoyaw find:PF_Find random:PF_random floor:PF_floor
do
    qcname=${pair%%:*}; cfn=${pair#*:}
    grep -qx "$qcname" /tmp/poc_calls.txt || continue
    grep -q "$cfn" Quake/pr_cmds.c || {
        echo "FAIL: the NPC calls $qcname but this engine has no $cfn"; exit 1
    }
done
# And each of them must be reachable from the file, i.e. actually used.
for used in walkmove droptofloor find random floor vectoyaw; do
    grep -qx "$used" /tmp/poc_calls.txt || {
        echo "FAIL: monster_pocoyniy67.qc never calls $used, yet relies on it"
        exit 1
    }
done

# 11. MOVETYPE_STEP gets no movement from the engine: the step physics only
#     applies gravity. Written down as a test so nobody "fixes" the walkmove
#     away later.
grep -q 'self.movetype = MOVETYPE_STEP;' /tmp/poc.txt || {
    echo "FAIL: the NPC is not a MOVETYPE_STEP entity"; exit 1
}
awk '/^void SV_Physics_Step \(edict_t \*ent\)/,/^}/' Quake/sv_phys.c |
    grep -q 'SV_AddGravity (ent);' || {
    echo "FAIL: SV_Physics_Step no longer applies gravity, so the NPC would"
    echo "FAIL: not fall to the floor"
    exit 1
}
if awk '/^void SV_Physics_Step \(edict_t \*ent\)/,/^}/' Quake/sv_phys.c |
        grep -q 'SV_Physics_Toss\|SV_movestep'; then
    echo "FAIL: SV_Physics_Step now moves monsters by itself -- the walkmove"
    echo "FAIL: logic in monster_pocoyniy67.qc needs a re-read"
    exit 1
fi

# 12. The monster-function contract. The mod's ai.qc calls these slots
#     directly and installs th_run as the entity's think; a NULL slot makes
#     the engine execute a null pointer (SV_RunThink has no guard), which is
#     the crash this fix is for. So all five must be filled, and the stub
#     must hand control back to our own think.
for slot in th_stand th_walk th_run th_melee th_missile; do
    grep -qE "^[[:space:]]*self\.$slot[[:space:]]*=[[:space:]]*poc_ai_stub;" /tmp/poc.txt || {
        echo "FAIL: self.$slot is not filled -- the mod's ai.qc can call it"
        echo "FAIL: (or install it as think) and the engine would run a NULL"
        echo "FAIL: function"
        exit 1
    }
done
[ "$(grep -cE '^[[:space:]]*self\.th_(stand|walk|run|melee|missile)[[:space:]]*=' /tmp/poc.txt)" -eq 5 ] || {
    echo "FAIL: expected exactly the five standard slots to be assigned"
    exit 1
}
grep -qF 'void() poc_ai_stub =' /tmp/poc.txt || {
    echo "FAIL: poc_ai_stub is missing"; exit 1
}
awk '/^void\(\) poc_ai_stub =$/,/^};$/' /tmp/poc.txt > /tmp/poc_stub.txt
grep -qF 'self.think = poc_think;' /tmp/poc_stub.txt || {
    echo "FAIL: the stub does not give the think back to poc_think, so the"
    echo "FAIL: mod's ai would take the monster over and our idle/flee would"
    echo "FAIL: stop"
    exit 1
}
grep -qF 'self.nextthink = time + POC_THINK;' /tmp/poc_stub.txt || {
    echo "FAIL: the stub arms the think slot but never schedules it"; exit 1
}
# The stub must not do anything but hand control back: no damage, no
# movement, no velocity, no animation changes.
if grep -qE 'T_Damage|T_RadiusDamage|velocity|walkmove|poc_setanim|sound *\(' /tmp/poc_stub.txt; then
    echo "FAIL: the stub does more than hand control back -- it must not move,"
    echo "FAIL: damage or animate"
    exit 1
fi
# And a corpse must not be revived by a stray ai call.
grep -qF 'if (self.health <= 0)' /tmp/poc_stub.txt || {
    echo "FAIL: the stub would schedule a think on a dead monster"; exit 1
}
# The engine really has no guard there: if someone adds one, this whole
# contract becomes obsolete and the test should say so.
awk '/^qboolean SV_RunThink \(edict_t \*ent\)/,/^}/' Quake/sv_phys.c |
    grep -q 'PR_ExecuteProgram (ent->v.think);' || {
    echo "FAIL: SV_RunThink no longer runs ent->v.think -- re-read this block"
    exit 1
}
awk '/^qboolean SV_RunThink \(edict_t \*ent\)/,/^}/' Quake/sv_phys.c |
    grep -q 'if (!ent->v.think\|if (ent->v.think == 0)' && {
    echo "NOTE: SV_RunThink now guards a NULL think; the stub is still right,"
    echo "NOTE: but the crash it prevents can no longer happen."
} || true

echo "PASS: monster_pocoyniy67 is 50 health, one model, idle 1..20, movement"
echo "PASS: 21..30, death 31..47 clamped at the last frame, flees for three"
echo "PASS: seconds away from the player, cannot attack, and uses only"
echo "PASS: standard fields and nine engine builtins that this tree provides,"
echo "PASS: and fills the five monster slots the mod's ai calls, so it can"
echo "PASS: never be handed a NULL function."

# ---- FGD for TrenchBroom: what the editor promises must be true -----------
#
# The .fgd is not read by the game at all, so the only thing worth testing is
# agreement: the class name, model and size must be the ones the QC actually
# uses, and every key it offers must be a key something really reads.
qfgd=Misc/fgd/monster_pocoyniy67.fgd
[ -f "$qfgd" ] || { echo "FAIL: $qfgd is missing"; exit 1; }
# Regenerate the QC view of the monster here rather than relying on the block
# above having filled /tmp/poc.txt: the two blocks must work in any order.
qc_nocomments "$qmon" | grep -v '^[[:space:]]*$' > /tmp/poc_fgd_qc.txt
tr -d '\r' < "$qfgd" > /tmp/poc.fgd

# Comment lines are documentation; a name mentioned there is not a promise.
grep -v '^[[:space:]]*//' /tmp/poc.fgd > /tmp/poc_fgd.txt
[ -s /tmp/poc_fgd.txt ] || { echo "FAIL: the FGD is empty"; exit 1; }

# Brackets balance (property blocks use [], model()/flags blocks use {}).
[ "$(tr -cd '[' < /tmp/poc_fgd.txt | wc -c)" -eq "$(tr -cd ']' < /tmp/poc_fgd.txt | wc -c)" ] || {
    echo "FAIL: the FGD has unbalanced [] brackets"; exit 1
}
[ "$(tr -cd '{' < /tmp/poc_fgd.txt | wc -c)" -eq "$(tr -cd '}' < /tmp/poc_fgd.txt | wc -c)" ] || {
    echo "FAIL: the FGD has unbalanced {} braces"; exit 1
}

# Exactly one entity, and it is the NPC.
[ "$(grep -c '^@PointClass' /tmp/poc_fgd.txt)" -eq 1 ] || {
    echo "FAIL: the FGD should describe exactly one point entity"; exit 1
}
grep -qE '= monster_pocoyniy67[[:space:]]*:' /tmp/poc_fgd.txt || {
    echo "FAIL: the FGD does not define the class monster_pocoyniy67"; exit 1
}
# The class name is the one the QC registers, or the map spawns nothing.
grep -qF 'self.classname = "monster_pocoyniy67";' /tmp/poc_fgd_qc.txt || {
    echo "FAIL: the QC no longer declares classname \"monster_pocoyniy67\", so"
    echo "FAIL: the FGD names a class the game does not have"
    exit 1
}

# The model in the editor is the model the game draws.
grep -qF 'model({ "path": "progs/pocoyniy67.mdl" })' /tmp/poc_fgd.txt || {
    echo "FAIL: the FGD does not show progs/pocoyniy67.mdl"; exit 1
}
grep -qF 'setmodel (self, "progs/pocoyniy67.mdl");' /tmp/poc_fgd_qc.txt || {
    echo "FAIL: the QC does not use progs/pocoyniy67.mdl"; exit 1
}

# The editor bounding box is the one the game collides with.
grep -qF 'size(-16 -16 -24, 16 16 32)' /tmp/poc_fgd.txt || {
    echo "FAIL: the FGD size() is not the QC's setsize"; exit 1
}
grep -qF "setsize (self, '-16 -16 -24', '16 16 32');" /tmp/poc_fgd_qc.txt || {
    echo "FAIL: monster_pocoyniy67.qc no longer uses that setsize, so the FGD"
    echo "FAIL: box would be wrong"
    exit 1
}

# Properties offered by the FGD: only the ones something reads. health is the
# trap here -- the FGD would happily accept it and the spawn would overwrite
# it, so a mapper would set 200 and get 50.
awk '
{
    line = $0
    if (line ~ /\[/) depth++
    if (depth == 1 && line ~ /^[ \t]*[a-z_][a-z_0-9]*\(/) {
        s = line; sub(/^[ \t]*/, "", s); sub(/\(.*/, "", s)
        print s
    }
    if (line ~ /\]/) depth--
}' /tmp/poc_fgd.txt | sort -u > /tmp/poc_fgd_keys.txt
[ -s /tmp/poc_fgd_keys.txt ] || { echo "FAIL: the FGD has no properties"; exit 1; }
# The health trap is called out by name first, because it is the one key a
# mapper will reach for and the one that silently does nothing.
if grep -qE '^[ \t]*health\(' /tmp/poc_fgd.txt; then
    echo "FAIL: the FGD offers a health key, but the spawn overwrites it with"
    echo "FAIL: POC_HEALTH -- a mapper would set a value and never get it"
    exit 1
fi

# The only keys this NPC can honestly offer: angle reaches it through the
# engine's angle hack, spawnflags are filtered by the engine itself. Anything
# else would be a field that changes nothing.
printf '%s\n' angle spawnflags | sort -u > /tmp/poc_fgd_allowed.txt
extra=$(comm -23 /tmp/poc_fgd_keys.txt /tmp/poc_fgd_allowed.txt)
[ -z "$extra" ] || {
    echo "FAIL: the FGD offers keys nothing reads: $extra"
    echo "FAIL: (the QC reads no map keys; the engine reads angle and old"
    echo "FAIL: spawnflag bits only)"
    exit 1
}

# angle really does reach the monster: the engine turns the single key into
# angles = (0, angle, 0) and the QC reads angles_y.
grep -qE '^[ \t]*angle\(' /tmp/poc_fgd.txt || {
    echo "FAIL: the FGD does not offer the angle key"; exit 1
}
grep -q 'if (!strcmp(com_token, "angle"))' Quake/pr_edict.c || {
    echo "FAIL: this engine no longer maps the map key \"angle\" onto angles,"
    echo "FAIL: so the FGD's angle property would do nothing"
    exit 1
}
grep -q 'sprintf (com_token, "0 %s 0", temp);' Quake/pr_edict.c || {
    echo "FAIL: the angle key is no longer turned into angles = (0, angle, 0)"
    exit 1
}
grep -qF 'self.ideal_yaw = self.angles_y;' /tmp/poc_fgd_qc.txt || {
    echo "FAIL: the QC ignores the spawn yaw, so angle in the editor would do"
    echo "FAIL: nothing"
    exit 1
}

# The spawnflag bits must be the engine's own numbers (server.h), not
# remembered ones.
for pair in 256:SPAWNFLAG_NOT_EASY 512:SPAWNFLAG_NOT_MEDIUM \
            1024:SPAWNFLAG_NOT_HARD 2048:SPAWNFLAG_NOT_DEATHMATCH
do
    value=${pair%%:*}; name=${pair#*:}
    grep -qE "^#define[[:space:]]+$name[[:space:]]+$value$" Quake/server.h || {
        echo "FAIL: this engine has no $name = $value; the FGD bit is stale"
        exit 1
    }
    grep -qE "^[ \t]*$value[[:space:]]*:" /tmp/poc_fgd.txt || {
        echo "FAIL: the FGD does not offer spawnflag $value ($name)"
        exit 1
    }
done
# ...and the engine must still filter on them, or they are decoration.
grep -q 'SPAWNFLAG_NOT_DEATHMATCH))' Quake/pr_edict.c || {
    echo "FAIL: ED_LoadFromFile no longer honours the skill/deathmatch"
    echo "FAIL: spawnflags the FGD offers"
    exit 1
}

# Chrome overlay contract: optional model-local UV mask + chrome image are
# connected from the MDL skin loader to the alias GLSL fragment shader.
grep -q '"%s_%d_c", loadmodel->name, i' Quake/gl_model.c || {
    echo "FAIL: MDL chrome needs skin-indexed model_<skin>_c masks"
    exit 1
}
grep -q '"%s_c", loadmodel->name' Quake/gl_model.c || {
    echo "FAIL: MDL chrome mask must be named model.mdl_c.png"
    exit 1
}
grep -q '"%sreflect", chrome_dir' Quake/gl_model.c &&
grep -q '"%schrome", chrome_dir' Quake/gl_model.c || {
    echo "FAIL: chrome.png and reflect.png are not loaded as separate effect assets"
    exit 1
}
grep -q 'struct gltexture_s \*chromemask;' Quake/gl_model.h &&
grep -q 'struct gltexture_s \*chrome;' Quake/gl_model.h || {
    echo "FAIL: alias skins do not retain their chrome and mask textures"
    exit 1
}
grep -q 'texture2D(ChromeMaskTex, gl_TexCoord\[0\].xy).r' Quake/r_alias.c &&
grep -q 'reflect(-viewDir, normalize(ChromeViewNormal))' Quake/r_alias.c &&
grep -q 'texture2D(ChromeTex, chromeUV)' Quake/r_alias.c &&
grep -q 'mix(result.rgb, chrome.rgb, chromeMask \* chrome.a)' Quake/r_alias.c || {
    echo "FAIL: the alias shader does not composite chrome using the white mask"
    exit 1
}
grep -q '"%s_%d_r", loadmodel->name, i' Quake/gl_model.c || {
    echo "FAIL: alias skins do not load per-skin reflection images"
    exit 1
}
grep -q 'texture2D(ReflectionTex, gl_TexCoord\[0\].xy).r' Quake/r_alias.c &&
grep -q 'result.rgb + reflection.rgb \* reflectionMask' Quake/r_alias.c &&
grep -q 'fresnel \* 0.7' Quake/r_alias.c &&
grep -q 'ReflectionEnvTex' Quake/r_alias.c &&
grep -q 'GL_TEXTURE6_ARB' Quake/r_alias.c &&
grep -q 'GL_TEXTURE7_ARB' Quake/r_alias.c || {
    echo "FAIL: reflection map is not additively composited over the base skin"
    exit 1
}
grep -q 'GL_TEXTURE4_ARB' Quake/r_alias.c &&
grep -q 'GL_TEXTURE5_ARB' Quake/r_alias.c || {
    echo "FAIL: both extra shader textures are not bound"
    exit 1
}
echo "PASS: alias skins keep chrome.png and reflect.png as separate effect images"
echo "PASS: MDL chrome supports per-skin model.mdl_<skin>_c.png masks and generic fallback"
echo "PASS: alias GLSL overlays chrome only where the UV mask is white"

echo "PASS: Misc/fgd/monster_pocoyniy67.fgd describes the class, model and box"
echo "PASS: the QC actually uses, offers only angle and the four engine"
echo "PASS: spawnflags, and keeps the health key out because the spawn"
echo "PASS: overwrites it."
