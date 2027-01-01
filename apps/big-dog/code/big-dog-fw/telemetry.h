#pragma once

#include "base.h"

// Lightweight, always-on CPU telemetry.
//
// Push/pop scopes are explicit and single-threaded:
//
//     Tele_PushFunc();                 // name = __FUNCTION__
//     ...
//     Tele_PopFunc();
//
//     Tele_PushScope("UI.Build");      // explicit region name
//     ...
//     Tele_PopScope();
//
// Every scope records QPC ticks (milliseconds) and TSC ticks (cycle proxy),
// inclusive and self time. Names are interned once per call site, so the hot
// path is just two clock reads and a stack push/pop.
//
// Scopes are only recorded inside an explicit phase (startup, frame or
// shutdown). Pushes outside a phase are balanced no-ops so instrumentation in
// platform functions called before startup or after shutdown is harmless.
//
// A capture records per-frame samples for N frames and writes a CSV on demand.
//
// Compile-time switches:
//   TELE_ENABLE               0 compiles the instrumentation out.
//   TELE_TRACE_PLATFORM       instruments the heavy Platform_* functions.
//   TELE_FRAME_HISTORY_ENABLE records the per-frame node timeline (memory heavy).

#ifndef TELE_ENABLE
#define TELE_ENABLE 1
#endif

#ifndef TELE_TRACE_PLATFORM
#define TELE_TRACE_PLATFORM 0
#endif

#ifndef TELE_FRAME_HISTORY_ENABLE
#define TELE_FRAME_HISTORY_ENABLE 0
#endif

#define TELE_MAX_ENTRIES          512
#define TELE_MAX_DEPTH            64
#define TELE_FRAME_RING           1000
#define TELE_CAPTURE_MAX_FRAMES   300
#define TELE_EMA_TAU_SECONDS      0.5
#define TELE_FRAME_HISTORY        300
#define TELE_FRAME_NODES          256
#define TELE_NODE_NONE            0xFFFFFFFFu

typedef enum Tele_Kind
{
    Tele_Kind_Func = 0,
    Tele_Kind_Scope = 1,
} Tele_Kind;

typedef enum Tele_BlockKind
{
    Tele_Block_None = 0,
    Tele_Block_Frame = 1,
    Tele_Block_Startup = 2,
    Tele_Block_Shutdown = 3,
} Tele_BlockKind;

typedef struct Tele_Entry
{
    const char *name;
    U32 kind;

    // current frame
    U64 calls;
    S64 incl_ticks;
    S64 self_ticks;
    U64 incl_tsc;
    U64 self_tsc;
    S64 max_ticks;

    // last finalized frame
    U64 last_calls;
    F64 last_incl_ms;
    F64 last_self_ms;
    F64 last_max_ms;

    // smoothing
    F64 ema_incl_ms;
    F64 ema_self_ms;
    F64 ema_incl_cycles;
    F64 ema_self_cycles;

    // capture accumulators
    U64 cap_calls;
    S64 cap_incl_ticks;
    S64 cap_self_ticks;
    U64 cap_incl_tsc;
    U64 cap_self_tsc;
    S64 cap_max_ticks;
} Tele_Entry;

typedef struct Tele_StackEntry
{
    S32 entry; // -1 = sentinel (depth overflow / outside a frame)
    U32 kind;
    U32 node_index; // index into the current frame record, or TELE_NODE_NONE
    U32 parent_node_index; // nearest recorded ancestor when this node was dropped
    S64 start_ticks;
    U64 start_tsc;
    S64 child_ticks;
    U64 child_tsc;
} Tele_StackEntry;

// One recorded scope invocation inside a frame. Nodes are stored in push order;
// parent/depth describe the call tree. dur_ms is inclusive.
typedef struct Tele_FrameNode
{
    const char *name;
    U32 parent;
    U32 kind;
    U16 depth;
    U16 _pad;
    F64 start_ms;
    F64 dur_ms;
} Tele_FrameNode;

typedef struct Tele_FrameRecord
{
    U64 index;
    F64 frame_ms;
    F64 cpu_ms;
    F64 wait_ms;
    F64 present_ms;
    F64 other_ms;
    F64 instrumented_ms;
    U64 calls;
    U64 draw_calls;
    U64 commands;
    U64 vertices;
    U32 node_count;
    U32 max_depth;
    B8 valid;
    B8 truncated;
    Tele_FrameNode nodes[TELE_FRAME_NODES];
} Tele_FrameRecord;

typedef struct Tele_FrameStats
{
    // last frame
    F64 last_frame_ms;
    F64 last_cpu_ms;
    F64 last_wait_ms;
    F64 last_present_ms;
    F64 last_other_ms;
    F64 last_instrumented_ms;

    // window (TELE_FRAME_RING frames)
    F64 avg_ms;
    F64 median_ms;
    F64 p99_ms;
    F64 low1_ms;
    F64 max_ms;
    F64 avg_fps;
    F64 low1_fps;
    F64 ema_ms;
    U32 sample_count;
    U64 stutters;
} Tele_FrameStats;

typedef struct Tele_EntryStats
{
    const char *name;
    U32 kind;
    U64 last_calls;
    F64 last_self_ms;
    F64 last_incl_ms;
    F64 last_max_ms;
    F64 ema_self_ms;
    F64 ema_incl_ms;
    F64 ema_self_cycles;
    F64 ema_incl_cycles;
} Tele_EntryStats;

typedef struct Tele_Diagnostics
{
    U32 dropped_entries;        // new call sites that did not fit in entries[]
    U32 stack_overflows;        // scopes that did not fit in stack[]
    U32 frame_nodes_dropped;    // nodes not recorded in the frame history
    U32 frames_truncated;       // finalized frames whose node list was truncated
    U32 outside_scopes;         // scopes pushed while no phase was active
} Tele_Diagnostics;

typedef struct Tele_State
{
    F64 qpc_freq;
    U32 main_thread_id;

    Tele_Entry entries[TELE_MAX_ENTRIES];
    U32 entry_count;

    Tele_StackEntry stack[TELE_MAX_DEPTH];
    U32 depth;
    U32 stack_overflow; // pushes inside a phase that did not fit in stack[]
    U32 outside_depth;  // balanced pushes outside any phase (not recorded)

    S64 block_start_ticks;
    U32 block_kind;

    F64 frame_ms_ring[TELE_FRAME_RING];
    U32 frame_ring_head;
    U32 frame_ring_count;

    Tele_FrameStats frame_stats;
    F64 ema_frame_ms;

#if TELE_FRAME_HISTORY_ENABLE
    Tele_FrameRecord frame_history[TELE_FRAME_HISTORY];
    U32 frame_history_head;
    U32 frame_history_count;
    U64 frame_counter;
    Tele_FrameRecord *current_frame;
    B8 frame_history_paused;
#else
    Tele_FrameRecord *current_frame;
#endif

    Tele_Diagnostics diagnostics;

    B8 reset_pending;

    B8 capture_pending;
    B8 capture_active;
    U32 capture_target;
    U32 capture_done;
    F64 capture_frame_ms[TELE_CAPTURE_MAX_FRAMES];
    char last_capture_path[260];
} Tele_State;

#if TELE_ENABLE
global_var Tele_State g_tele;
#endif

#if TELE_ENABLE

//
// CLOCK
//

function S64
Tele_Qpc(void)
{
    LARGE_INTEGER li;
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

function U64
Tele_Tsc(void)
{
    return __rdtsc();
}

function F64
Tele_TicksToMs(S64 ticks)
{
    if(g_tele.qpc_freq <= 0.0)
    {
        return 0.0;
    }
    return (F64)ticks * 1000.0 / g_tele.qpc_freq;
}

//
// ENTRY TABLE
//

function S32
Tele_FindEntry(const char *name)
{
    for(U32 i = 0; i < g_tele.entry_count; i += 1)
    {
        if(strcmp(g_tele.entries[i].name, name) == 0)
        {
            return (S32)i;
        }
    }

    return -1;
}

function S32
Tele_Intern(const char *name, U32 kind)
{
    S32 existing = Tele_FindEntry(name);
    if(existing >= 0)
    {
        return existing;
    }

    if(g_tele.entry_count >= TELE_MAX_ENTRIES)
    {
        g_tele.diagnostics.dropped_entries += 1;
        return 0; // overflow bucket
    }

    U32 index = g_tele.entry_count;
    g_tele.entry_count += 1;

    Tele_Entry *entry = &g_tele.entries[index];
    *entry = {};
    entry->name = name;
    entry->kind = kind;

    return (S32)index;
}

//
// SCOPES
//

function void Tele_Init(void);
function void Tele_WriteCapture(void);
function char *Platform_Path(char *buffer, USize cap, const char *relative);

function void
Tele_PushId(U32 entry_index, U32 kind, const char *file, S32 line)
{
    (void)file;
    (void)line;

    if(g_tele.qpc_freq <= 0.0)
    {
        Tele_Init();
    }

    B8 on_main_thread = (GetCurrentThreadId() == g_tele.main_thread_id);
    if(!on_main_thread)
    {
        return;
    }

    B8 outside_phase = (g_tele.block_kind == Tele_Block_None);
    if(outside_phase)
    {
        // Keep push/pop balanced; scopes outside a phase are not recorded.
        g_tele.outside_depth += 1;
        g_tele.diagnostics.outside_scopes += 1;
        return;
    }

    B8 stack_full = (g_tele.depth >= TELE_MAX_DEPTH);
    if(stack_full)
    {
        g_tele.stack_overflow += 1;
        g_tele.diagnostics.stack_overflows += 1;
        return;
    }

    if(entry_index >= g_tele.entry_count)
    {
        entry_index = 0;
    }

    U32 level = g_tele.depth;
    Tele_StackEntry *entry = &g_tele.stack[level];
    entry->entry = (S32)entry_index;
    entry->kind = kind;
    entry->node_index = TELE_NODE_NONE;
    entry->parent_node_index = TELE_NODE_NONE;
    S64 start_ticks = Tele_Qpc();
    entry->start_ticks = start_ticks;
    entry->start_tsc = Tele_Tsc();
    entry->child_ticks = 0;
    entry->child_tsc = 0;
    g_tele.depth += 1;

    g_tele.entries[entry_index].calls += 1;

#if TELE_FRAME_HISTORY_ENABLE
    Tele_FrameRecord *frame = g_tele.current_frame;
    if(frame)
    {
        frame->calls += 1;

        U32 parent_node = TELE_NODE_NONE;
        if(level > 0)
        {
            Tele_StackEntry *parent_entry = &g_tele.stack[level - 1];
            B8 parent_recorded = (parent_entry->node_index != TELE_NODE_NONE);
            parent_node = parent_recorded ? parent_entry->node_index : parent_entry->parent_node_index;
        }
        entry->parent_node_index = parent_node;

        B8 node_fits = (frame->node_count < TELE_FRAME_NODES);
        if(node_fits)
        {
            U32 node_index = frame->node_count;
            frame->node_count += 1;

            Tele_FrameNode *node = &frame->nodes[node_index];
            node->name = g_tele.entries[entry_index].name;
            node->parent = parent_node;
            node->kind = kind;
            node->depth = (U16)level;
            node->_pad = 0;
            node->start_ms = Tele_TicksToMs(start_ticks - g_tele.block_start_ticks);
            node->dur_ms = 0.0;

            entry->node_index = node_index;

            U32 levels = level + 1;
            if(levels > frame->max_depth)
            {
                frame->max_depth = levels;
            }
        }
        else
        {
            frame->truncated = true;
            g_tele.diagnostics.frame_nodes_dropped += 1;
        }
    }
#else
    (void)start_ticks;
#endif
}

function void
Tele_PopInternal(U32 kind, const char *file, S32 line)
{
    if(g_tele.qpc_freq <= 0.0)
    {
        return;
    }

    B8 on_main_thread = (GetCurrentThreadId() == g_tele.main_thread_id);
    if(!on_main_thread)
    {
        return;
    }

    if(g_tele.outside_depth > 0)
    {
        g_tele.outside_depth -= 1;
        return;
    }

    if(g_tele.stack_overflow > 0)
    {
        g_tele.stack_overflow -= 1;
        return;
    }

    if(g_tele.depth == 0)
    {
        printf("telemetry: pop with empty stack at %s:%d\n", file, line);
        Assertion_L(file, __FUNCTION__, line, false);
        return;
    }

    g_tele.depth -= 1;
    Tele_StackEntry *entry = &g_tele.stack[g_tele.depth];

    if(entry->entry < 0)
    {
        return; // sentinel
    }

    if(entry->kind != kind)
    {
        printf("telemetry: pop kind mismatch at %s:%d\n", file, line);
        Assertion_L(file, __FUNCTION__, line, false);
    }

    if(g_tele.block_kind == Tele_Block_None)
    {
        return;
    }

    S64 end_ticks = Tele_Qpc();
    U64 end_tsc = Tele_Tsc();

    S64 incl_ticks = end_ticks - entry->start_ticks;
    U64 incl_tsc = end_tsc - entry->start_tsc;

#if TELE_FRAME_HISTORY_ENABLE
    if(g_tele.current_frame && entry->node_index != TELE_NODE_NONE)
    {
        g_tele.current_frame->nodes[entry->node_index].dur_ms = Tele_TicksToMs(incl_ticks);
    }
#endif

    S64 self_ticks = incl_ticks - entry->child_ticks;
    if(self_ticks < 0)
    {
        self_ticks = 0;
    }

    U64 self_tsc = (incl_tsc >= entry->child_tsc) ? (incl_tsc - entry->child_tsc) : 0;

    Tele_Entry *stats = &g_tele.entries[entry->entry];
    stats->incl_ticks += incl_ticks;
    stats->self_ticks += self_ticks;
    stats->incl_tsc += incl_tsc;
    stats->self_tsc += self_tsc;

    if(incl_ticks > stats->max_ticks)
    {
        stats->max_ticks = incl_ticks;
    }

    if(g_tele.depth > 0)
    {
        Tele_StackEntry *parent = &g_tele.stack[g_tele.depth - 1];
        if(parent->entry >= 0)
        {
            parent->child_ticks += incl_ticks;
            parent->child_tsc += incl_tsc;
        }
    }
}

function void
Tele_PushCachedInternal(S32 *cached_id, const char *name, U32 kind, const char *file, S32 line)
{
    if(g_tele.qpc_freq <= 0.0)
    {
        Tele_Init();
    }

    if(*cached_id < 0)
    {
        *cached_id = Tele_Intern(name, kind);
    }

    Tele_PushId((U32)*cached_id, kind, file, line);
}

#define Tele_PushFunc() \
    do { static S32 _tele_func_id = -1; Tele_PushCachedInternal(&_tele_func_id, __FUNCTION__, Tele_Kind_Func, __FILE__, __LINE__); } while(0)

#define Tele_PopFunc() \
    do { Tele_PopInternal(Tele_Kind_Func, __FILE__, __LINE__); } while(0)

#define Tele_PushScope(name) \
    do { static S32 _tele_scope_id = -1; Tele_PushCachedInternal(&_tele_scope_id, (name), Tele_Kind_Scope, __FILE__, __LINE__); } while(0)

#define Tele_PopScope() \
    do { Tele_PopInternal(Tele_Kind_Scope, __FILE__, __LINE__); } while(0)

//
// FRAME STATS
//

function S32
Tele_CompareF64(const void *va, const void *vb)
{
    F64 a = *(const F64 *)va;
    F64 b = *(const F64 *)vb;

    if(a < b) return -1;
    if(a > b) return 1;
    return 0;
}

function void
Tele_StatsFromSamples(F64 *samples, U32 count, Tele_FrameStats *out)
{
    *out = {};

    if(count == 0)
    {
        return;
    }

    qsort(samples, count, sizeof(F64), Tele_CompareF64);

    F64 sum = 0.0;
    for(U32 i = 0; i < count; i += 1)
    {
        sum += samples[i];
    }

    F64 avg_ms = sum / (F64)count;
    F64 median_ms = samples[count / 2];

    // p99 is the first sample of the worst 1% tail; low1_ms is the mean of that
    // tail (the "1% low" frame time). stutters are frames above 2x the median.
    U32 tail_count = (U32)ceilf((F32)count * 0.01f);
    if(tail_count < 1) tail_count = 1;
    if(tail_count > count) tail_count = count;

    F64 tail_sum = 0.0;
    for(U32 i = count - tail_count; i < count; i += 1)
    {
        tail_sum += samples[i];
    }

    F64 low1_ms = tail_sum / (F64)tail_count;

    out->avg_ms = avg_ms;
    out->median_ms = median_ms;
    out->p99_ms = samples[count - tail_count];
    out->low1_ms = low1_ms;
    out->max_ms = samples[count - 1];
    out->avg_fps = (avg_ms > 0.0) ? (1000.0 / avg_ms) : 0.0;
    out->low1_fps = (low1_ms > 0.0) ? (1000.0 / low1_ms) : 0.0;
    out->sample_count = count;

    F64 stutter_limit = median_ms * 2.0;
    U64 stutters = 0;
    for(U32 i = 0; i < count; i += 1)
    {
        if(samples[i] > stutter_limit)
        {
            stutters += 1;
        }
    }
    out->stutters = stutters;
}

//
// LIFECYCLE
//

function void
Tele_Init(void)
{
    if(g_tele.qpc_freq > 0.0)
    {
        return;
    }

    LARGE_INTEGER li;
    QueryPerformanceFrequency(&li);
    g_tele.qpc_freq = (F64)li.QuadPart;
    g_tele.main_thread_id = (U32)GetCurrentThreadId();
    Assertion(g_tele.qpc_freq > 0.0);

    // Entry 0 is the overflow bucket, so it never gets a real name.
    g_tele.entries[0].name = "telemetry.overflow";
    g_tele.entries[0].kind = Tele_Kind_Scope;
    g_tele.entry_count = 1;
}

function void
Tele_ApplyReset(void)
{
    for(U32 i = 0; i < g_tele.entry_count; i += 1)
    {
        Tele_Entry *entry = &g_tele.entries[i];
        const char *name = entry->name;
        U32 kind = entry->kind;
        *entry = {};
        entry->name = name;
        entry->kind = kind;
    }

    g_tele.frame_ring_head = 0;
    g_tele.frame_ring_count = 0;
    g_tele.frame_stats = {};
    g_tele.ema_frame_ms = 0.0;

#if TELE_FRAME_HISTORY_ENABLE
    g_tele.frame_history_head = 0;
    g_tele.frame_history_count = 0;
    g_tele.frame_counter = 0;
    g_tele.frame_history_paused = false;
#endif
    g_tele.current_frame = NULL;

    g_tele.capture_pending = false;
    g_tele.capture_active = false;
    g_tele.capture_done = 0;

    g_tele.reset_pending = false;
}

function void
Tele_ResetCurrentEntries(void)
{
    for(U32 i = 0; i < g_tele.entry_count; i += 1)
    {
        Tele_Entry *entry = &g_tele.entries[i];
        entry->calls = 0;
        entry->incl_ticks = 0;
        entry->self_ticks = 0;
        entry->incl_tsc = 0;
        entry->self_tsc = 0;
        entry->max_ticks = 0;
    }
}

function void
Tele_FrameBegin(void)
{
    if(g_tele.qpc_freq <= 0.0)
    {
        Tele_Init();
    }

    if(g_tele.reset_pending)
    {
        Tele_ApplyReset();
    }

    B8 phase_closed = (g_tele.block_kind == Tele_Block_None);
    B8 scopes_balanced = (g_tele.depth == 0) && (g_tele.stack_overflow == 0) && (g_tele.outside_depth == 0);
    Assertion(phase_closed);
    Assertion(scopes_balanced);

    g_tele.block_kind = Tele_Block_Frame;
    g_tele.depth = 0;
    g_tele.stack_overflow = 0;
    g_tele.outside_depth = 0;
    g_tele.block_start_ticks = Tele_Qpc();

    Tele_ResetCurrentEntries();

    g_tele.current_frame = NULL;
#if TELE_FRAME_HISTORY_ENABLE
    U64 frame_index = g_tele.frame_counter;
    g_tele.frame_counter += 1;

    if(!g_tele.frame_history_paused)
    {
        Tele_FrameRecord *record = &g_tele.frame_history[g_tele.frame_history_head];
        record->index = frame_index;
        record->valid = false;
        record->truncated = false;
        record->node_count = 0;
        record->max_depth = 0;
        record->calls = 0;
        record->draw_calls = 0;
        record->commands = 0;
        record->vertices = 0;
        g_tele.current_frame = record;
    }
#endif

    if(g_tele.capture_pending)
    {
        g_tele.capture_pending = false;
        g_tele.capture_active = true;
        g_tele.capture_done = 0;

        for(U32 i = 0; i < g_tele.entry_count; i += 1)
        {
            Tele_Entry *entry = &g_tele.entries[i];
            entry->cap_calls = 0;
            entry->cap_incl_ticks = 0;
            entry->cap_self_ticks = 0;
            entry->cap_incl_tsc = 0;
            entry->cap_self_tsc = 0;
            entry->cap_max_ticks = 0;
        }
    }
}

function void
Tele_FrameAbort(void)
{
    g_tele.depth = 0;
    g_tele.stack_overflow = 0;
    g_tele.outside_depth = 0;
    g_tele.current_frame = NULL;
    g_tele.block_kind = Tele_Block_None;
}

function void
Tele_FrameEnd(void)
{
    if(g_tele.block_kind != Tele_Block_Frame)
    {
        return;
    }

    S64 end_ticks = Tele_Qpc();
    F64 frame_ms = Tele_TicksToMs(end_ticks - g_tele.block_start_ticks);
    if(frame_ms < 0.0)
    {
        frame_ms = 0.0;
    }

    if(g_tele.depth != 0 || g_tele.stack_overflow != 0)
    {
        printf("telemetry: %u unbalanced scope(s) at frame end\n", (unsigned)(g_tele.depth + g_tele.stack_overflow));
        Assertion(g_tele.depth == 0 && g_tele.stack_overflow == 0);
        g_tele.depth = 0;
        g_tele.stack_overflow = 0;
    }

    F32 dt = (F32)(frame_ms * 0.001);
    F32 alpha = 1.0f - expf(-dt / (F32)TELE_EMA_TAU_SECONDS);
    if(alpha < 0.0f) alpha = 0.0f;
    if(alpha > 1.0f) alpha = 1.0f;

    F64 instrumented_ms = 0.0;

    for(U32 i = 0; i < g_tele.entry_count; i += 1)
    {
        Tele_Entry *entry = &g_tele.entries[i];

        F64 incl_ms = Tele_TicksToMs(entry->incl_ticks);
        F64 self_ms = Tele_TicksToMs(entry->self_ticks);

        entry->last_calls = entry->calls;
        entry->last_incl_ms = incl_ms;
        entry->last_self_ms = self_ms;
        entry->last_max_ms = Tele_TicksToMs(entry->max_ticks);

        entry->ema_incl_ms += (incl_ms - entry->ema_incl_ms) * alpha;
        entry->ema_self_ms += (self_ms - entry->ema_self_ms) * alpha;
        entry->ema_incl_cycles += ((F64)entry->incl_tsc - entry->ema_incl_cycles) * alpha;
        entry->ema_self_cycles += ((F64)entry->self_tsc - entry->ema_self_cycles) * alpha;

        instrumented_ms += self_ms;
    }

    g_tele.ema_frame_ms += (frame_ms - g_tele.ema_frame_ms) * alpha;

    if(g_tele.capture_active)
    {
        U32 slot = g_tele.capture_done;
        if(slot < TELE_CAPTURE_MAX_FRAMES)
        {
            g_tele.capture_frame_ms[slot] = frame_ms;

            for(U32 i = 0; i < g_tele.entry_count; i += 1)
            {
                Tele_Entry *entry = &g_tele.entries[i];
                entry->cap_calls += entry->calls;
                entry->cap_incl_ticks += entry->incl_ticks;
                entry->cap_self_ticks += entry->self_ticks;
                entry->cap_incl_tsc += entry->incl_tsc;
                entry->cap_self_tsc += entry->self_tsc;

                if(entry->max_ticks > entry->cap_max_ticks)
                {
                    entry->cap_max_ticks = entry->max_ticks;
                }
            }

            g_tele.capture_done = slot + 1;
        }

        if(g_tele.capture_done >= g_tele.capture_target)
        {
            Tele_WriteCapture();
            g_tele.capture_active = false;
        }
    }

    g_tele.frame_ms_ring[g_tele.frame_ring_head] = frame_ms;
    g_tele.frame_ring_head = (g_tele.frame_ring_head + 1) % TELE_FRAME_RING;
    if(g_tele.frame_ring_count < TELE_FRAME_RING)
    {
        g_tele.frame_ring_count += 1;
    }

    F64 samples[TELE_FRAME_RING];
    U32 sample_count = g_tele.frame_ring_count;
    for(U32 i = 0; i < sample_count; i += 1)
    {
        U32 index = (g_tele.frame_ring_head + TELE_FRAME_RING - sample_count + i) % TELE_FRAME_RING;
        samples[i] = g_tele.frame_ms_ring[index];
    }

    Tele_StatsFromSamples(samples, sample_count, &g_tele.frame_stats);

    S32 wait_index = Tele_FindEntry("Present.Wait");
    S32 present_index = Tele_FindEntry("D3D.Present");
    F64 wait_ms = (wait_index >= 0) ? g_tele.entries[wait_index].last_self_ms : 0.0;
    F64 present_ms = (present_index >= 0) ? g_tele.entries[present_index].last_self_ms : 0.0;

    F64 cpu_ms = instrumented_ms - wait_ms - present_ms;
    if(cpu_ms < 0.0) cpu_ms = 0.0;

    // Everything the scopes did not account for (loop bookkeeping, uninstrumented
    // code). cpu_ms excludes the blocking wait/present portions.
    F64 other_ms = frame_ms - instrumented_ms;
    if(other_ms < 0.0) other_ms = 0.0;

    g_tele.frame_stats.last_frame_ms = frame_ms;
    g_tele.frame_stats.last_instrumented_ms = instrumented_ms;
    g_tele.frame_stats.last_wait_ms = wait_ms;
    g_tele.frame_stats.last_present_ms = present_ms;
    g_tele.frame_stats.last_cpu_ms = cpu_ms;
    g_tele.frame_stats.last_other_ms = other_ms;
    g_tele.frame_stats.ema_ms = g_tele.ema_frame_ms;

    if(g_tele.current_frame)
    {
        Tele_FrameRecord *record = g_tele.current_frame;
        record->frame_ms = frame_ms;
        record->instrumented_ms = instrumented_ms;
        record->wait_ms = wait_ms;
        record->present_ms = present_ms;
        record->cpu_ms = cpu_ms;
        record->other_ms = other_ms;
        record->valid = true;

        if(record->truncated)
        {
            g_tele.diagnostics.frames_truncated += 1;
        }

        g_tele.current_frame = NULL;
#if TELE_FRAME_HISTORY_ENABLE
        g_tele.frame_history_head = (g_tele.frame_history_head + 1) % TELE_FRAME_HISTORY;
        if(g_tele.frame_history_count < TELE_FRAME_HISTORY)
        {
            g_tele.frame_history_count += 1;
        }
#endif
    }

    g_tele.block_kind = Tele_Block_None;
}

//
// LIFECYCLE PHASES (startup / shutdown)
//

typedef struct Tele_StartupRow
{
    const char *name;
    F64 incl_ms;
    F64 self_ms;
    U64 calls;
    U64 cycles;
} Tele_StartupRow;

function S32
Tele_StartupRowCmp(const void *va, const void *vb)
{
    const Tele_StartupRow *a = (const Tele_StartupRow *)va;
    const Tele_StartupRow *b = (const Tele_StartupRow *)vb;

    if(a->incl_ms < b->incl_ms) return 1;
    if(a->incl_ms > b->incl_ms) return -1;
    return 0;
}

function void
Tele_PhaseBegin(U32 kind)
{
    if(g_tele.qpc_freq <= 0.0)
    {
        Tele_Init();
    }

    B8 phase_closed = (g_tele.block_kind == Tele_Block_None);
    if(!phase_closed)
    {
        printf("telemetry: phase begin while another block is open\n");
        Assertion(g_tele.block_kind == Tele_Block_None);
        return;
    }

    B8 scopes_balanced = (g_tele.depth == 0) && (g_tele.stack_overflow == 0) && (g_tele.outside_depth == 0);
    if(!scopes_balanced)
    {
        printf("telemetry: %u unbalanced scope(s) at phase begin\n",
               (unsigned)(g_tele.depth + g_tele.stack_overflow + g_tele.outside_depth));
        Assertion(scopes_balanced);
    }

    g_tele.block_kind = kind;
    g_tele.depth = 0;
    g_tele.stack_overflow = 0;
    g_tele.outside_depth = 0;
    g_tele.block_start_ticks = Tele_Qpc();
    Tele_ResetCurrentEntries();
}

function void
Tele_PhaseEnd(U32 expected_kind, const char *label)
{
    B8 phase_matches = (g_tele.block_kind == expected_kind);
    if(!phase_matches)
    {
        return;
    }

    S64 end_ticks = Tele_Qpc();
    F64 total_ms = Tele_TicksToMs(end_ticks - g_tele.block_start_ticks);

    if(g_tele.depth != 0 || g_tele.stack_overflow != 0)
    {
        printf("telemetry: %u unbalanced scope(s) at %s end\n",
               (unsigned)(g_tele.depth + g_tele.stack_overflow), label);
        Assertion(g_tele.depth == 0 && g_tele.stack_overflow == 0);
        g_tele.depth = 0;
        g_tele.stack_overflow = 0;
    }

    static Tele_StartupRow rows[TELE_MAX_ENTRIES];
    U32 row_count = 0;

    for(U32 i = 0; i < g_tele.entry_count && row_count < ArrayCount(rows); i += 1)
    {
        Tele_Entry *entry = &g_tele.entries[i];
        if(entry->calls == 0)
        {
            continue;
        }

        Tele_StartupRow *row = &rows[row_count];
        row->name = entry->name;
        row->incl_ms = Tele_TicksToMs(entry->incl_ticks);
        row->self_ms = Tele_TicksToMs(entry->self_ticks);
        row->calls = entry->calls;
        row->cycles = entry->incl_tsc;
        row_count += 1;
    }

    qsort(rows, row_count, sizeof(rows[0]), Tele_StartupRowCmp);

    printf("[%s] total %.2f ms\n", label, total_ms);
    printf("[%s] incl is inclusive; nested rows overlap\n", label);

    for(U32 i = 0; i < row_count; i += 1)
    {
        Tele_StartupRow *row = &rows[i];
        printf("[%s] %-36s %8.2f ms  self %7.2f  calls %llu  cycles %llu\n",
               label,
               row->name,
               row->incl_ms,
               row->self_ms,
               (unsigned long long)row->calls,
               (unsigned long long)row->cycles);
    }

    Tele_Diagnostics *diag = &g_tele.diagnostics;
    B8 has_diagnostics = diag->dropped_entries != 0 || diag->stack_overflows != 0 ||
                         diag->frame_nodes_dropped != 0 || diag->frames_truncated != 0;
    if(has_diagnostics)
    {
        printf("[%s] diagnostics: dropped_entries=%u stack_overflows=%u frame_nodes_dropped=%u frames_truncated=%u\n",
               label,
               (unsigned)diag->dropped_entries,
               (unsigned)diag->stack_overflows,
               (unsigned)diag->frame_nodes_dropped,
               (unsigned)diag->frames_truncated);
    }

    fflush(stdout);

    g_tele.block_kind = Tele_Block_None;
    g_tele.depth = 0;
    g_tele.stack_overflow = 0;
}

function void
Tele_StartupBegin(void)
{
    Tele_PhaseBegin(Tele_Block_Startup);
}

function void
Tele_StartupEnd(void)
{
    Tele_PhaseEnd(Tele_Block_Startup, "startup");
}

function void
Tele_ShutdownBegin(void)
{
    Tele_PhaseBegin(Tele_Block_Shutdown);
}

function void
Tele_ShutdownEnd(void)
{
    Tele_PhaseEnd(Tele_Block_Shutdown, "shutdown");
}

//
// CAPTURE
//

function void
Tele_CaptureRequest(U32 frames)
{
    if(frames == 0)
    {
        frames = TELE_CAPTURE_MAX_FRAMES;
    }

    if(frames > TELE_CAPTURE_MAX_FRAMES)
    {
        frames = TELE_CAPTURE_MAX_FRAMES;
    }

    if(g_tele.capture_active || g_tele.capture_pending)
    {
        return;
    }

    g_tele.capture_target = frames;
    g_tele.capture_pending = true;
}

function void
Tele_Reset(void)
{
    g_tele.reset_pending = true;
}

typedef struct Tele_CapRow
{
    const char *name;
    U32 kind;
    U64 calls;
    F64 self_ms;
    F64 incl_ms;
    U64 self_cycles;
    U64 incl_cycles;
    F64 max_ms;
} Tele_CapRow;

function S32
Tele_CapRowCmp(const void *va, const void *vb)
{
    const Tele_CapRow *a = (const Tele_CapRow *)va;
    const Tele_CapRow *b = (const Tele_CapRow *)vb;

    if(a->self_ms < b->self_ms) return 1;
    if(a->self_ms > b->self_ms) return -1;
    return 0;
}

function void
Tele_WriteCapture(void)
{
    if(g_tele.capture_done == 0)
    {
        return;
    }

    char telemetry_dir[260];
    Platform_Path(telemetry_dir, sizeof(telemetry_dir), "telemetry");
    CreateDirectoryA(telemetry_dir, NULL);

    SYSTEMTIME now;
    GetLocalTime(&now);

    char path[260];
    String8Buffer path_buffer = String8Buffer_Fixed(path, sizeof(path) - 1);
    B8 path_ok = String8Buffer_PushV(null, &path_buffer,
                                     "telemetry\\capture_%04u%02u%02u_%02u%02u%02u_%03u.csv",
                                     (unsigned)now.wYear, (unsigned)now.wMonth, (unsigned)now.wDay,
                                     (unsigned)now.wHour, (unsigned)now.wMinute, (unsigned)now.wSecond,
                                     (unsigned)now.wMilliseconds);
    if(!path_ok)
    {
        ErrorStatus err = {};
        ErrorStatus_Set(&err, ErrorCode_Platform_FileWrite,
                        "Telemetry capture path is too long");
        ErrorStatus_Report(&err);
        return;
    }

    char full_path[260];
    String8Buffer full_path_buffer = String8Buffer_Fixed(full_path, sizeof(full_path) - 1);
    B8 full_path_ok = String8Buffer_PushCString(null, &full_path_buffer, telemetry_dir) &&
                      String8Buffer_PushCString(null, &full_path_buffer, "\\") &&
                      String8Buffer_PushCString(null, &full_path_buffer, path);
    if(!full_path_ok)
    {
        ErrorStatus err = {};
        ErrorStatus_Set(&err, ErrorCode_Platform_FileWrite,
                        "Telemetry capture path is too long");
        ErrorStatus_Report(&err);
        return;
    }

    FILE *file = fopen(full_path, "wb");
    if(!file)
    {
        ErrorStatus err = {};
        ErrorStatus_Set(&err, ErrorCode_Platform_FileWrite,
                        "Could not open telemetry capture '%s'", full_path);
        ErrorStatus_Report(&err);
        return;
    }

    F64 samples[TELE_CAPTURE_MAX_FRAMES];
    for(U32 i = 0; i < g_tele.capture_done; i += 1)
    {
        samples[i] = g_tele.capture_frame_ms[i];
    }

    Tele_FrameStats capture_stats;
    Tele_StatsFromSamples(samples, g_tele.capture_done, &capture_stats);

    F64 total_frame_ms = 0.0;
    for(U32 i = 0; i < g_tele.capture_done; i += 1)
    {
        total_frame_ms += g_tele.capture_frame_ms[i];
    }

    fprintf(file, "# telemetry capture\n");
    fprintf(file, "# frames,%u\n", (unsigned)g_tele.capture_done);
    fprintf(file, "# avg_ms,%.3f\n", capture_stats.avg_ms);
    fprintf(file, "# median_ms,%.3f\n", capture_stats.median_ms);
    fprintf(file, "# p99_ms,%.3f\n", capture_stats.p99_ms);
    fprintf(file, "# low1_ms,%.3f\n", capture_stats.low1_ms);
    fprintf(file, "# low1_fps,%.2f\n", capture_stats.low1_fps);
    fprintf(file, "# max_ms,%.3f\n", capture_stats.max_ms);
    fprintf(file, "# stutters,%llu\n", (unsigned long long)capture_stats.stutters);
    fprintf(file, "kind,name,calls,calls_per_frame,self_ms_total,self_ms_per_frame,self_pct_frame,incl_ms_total,incl_ms_per_frame,incl_pct_frame,self_cycles_total,self_cycles_per_frame,max_ms\n");

    static Tele_CapRow rows[TELE_MAX_ENTRIES];
    U32 row_count = 0;

    for(U32 i = 0; i < g_tele.entry_count && row_count < ArrayCount(rows); i += 1)
    {
        Tele_Entry *entry = &g_tele.entries[i];
        if(entry->cap_calls == 0)
        {
            continue;
        }

        Tele_CapRow *row = &rows[row_count];
        row->name = entry->name;
        row->kind = entry->kind;
        row->calls = entry->cap_calls;
        row->self_ms = Tele_TicksToMs(entry->cap_self_ticks);
        row->incl_ms = Tele_TicksToMs(entry->cap_incl_ticks);
        row->self_cycles = entry->cap_self_tsc;
        row->incl_cycles = entry->cap_incl_tsc;
        row->max_ms = Tele_TicksToMs(entry->cap_max_ticks);
        row_count += 1;
    }

    qsort(rows, row_count, sizeof(rows[0]), Tele_CapRowCmp);

    F64 frames = (F64)g_tele.capture_done;

    for(U32 i = 0; i < row_count; i += 1)
    {
        Tele_CapRow *row = &rows[i];
        F64 calls_avg = (F64)row->calls / frames;
        F64 self_avg = row->self_ms / frames;
        F64 incl_avg = row->incl_ms / frames;
        F64 self_pct = (total_frame_ms > 0.0) ? (row->self_ms / total_frame_ms * 100.0) : 0.0;
        F64 incl_pct = (total_frame_ms > 0.0) ? (row->incl_ms / total_frame_ms * 100.0) : 0.0;
        F64 cycles_avg = (F64)row->self_cycles / frames;

        fprintf(file, "%s,%s,%llu,%.2f,%.3f,%.3f,%.2f,%.3f,%.3f,%.2f,%llu,%.1f,%.3f\n",
                (row->kind == Tele_Kind_Func) ? "func" : "scope",
                row->name,
                (unsigned long long)row->calls,
                calls_avg,
                row->self_ms,
                self_avg,
                self_pct,
                row->incl_ms,
                incl_avg,
                incl_pct,
                (unsigned long long)row->self_cycles,
                cycles_avg,
                row->max_ms);
    }

    B8 write_failed = (ferror(file) != 0);
    if(fclose(file) != 0)
    {
        write_failed = true;
    }

    if(write_failed)
    {
        ErrorStatus err = {};
        ErrorStatus_Set(&err, ErrorCode_Platform_FileWrite,
                        "Failed writing telemetry capture '%s'", full_path);
        ErrorStatus_Report(&err);
        return;
    }

    String8 last_capture = String8_FromCString(full_path);
    if(last_capture.len > sizeof(g_tele.last_capture_path) - 1)
    {
        last_capture.len = sizeof(g_tele.last_capture_path) - 1;
    }
    for(USize i = 0; i < last_capture.len; i += 1)
    {
        g_tele.last_capture_path[i] = (char)last_capture.data[i];
    }
    g_tele.last_capture_path[last_capture.len] = 0;
    Log_WriteF(LogLevel_Info, "telemetry: capture written to %s", full_path);
}

//
// QUERY
//

function U32
Tele_GetEntryCount(void)
{
    return g_tele.entry_count;
}

function B8
Tele_GetEntryStats(U32 index, Tele_EntryStats *out)
{
    if(index >= g_tele.entry_count)
    {
        return false;
    }

    Tele_Entry *entry = &g_tele.entries[index];
    out->name = entry->name;
    out->kind = entry->kind;
    out->last_calls = entry->last_calls;
    out->last_self_ms = entry->last_self_ms;
    out->last_incl_ms = entry->last_incl_ms;
    out->last_max_ms = entry->last_max_ms;
    out->ema_self_ms = entry->ema_self_ms;
    out->ema_incl_ms = entry->ema_incl_ms;
    out->ema_self_cycles = entry->ema_self_cycles;
    out->ema_incl_cycles = entry->ema_incl_cycles;

    return true;
}

function const Tele_FrameStats *
Tele_GetFrameStats(void)
{
    return &g_tele.frame_stats;
}

function void
Tele_FrameSetCounters(U64 draw_calls, U64 commands, U64 vertices)
{
    if(g_tele.block_kind == Tele_Block_Frame && g_tele.current_frame)
    {
        g_tele.current_frame->draw_calls = draw_calls;
        g_tele.current_frame->commands = commands;
        g_tele.current_frame->vertices = vertices;
    }
}

function void
Tele_SetFrameHistoryPaused(B8 paused)
{
#if TELE_FRAME_HISTORY_ENABLE
    g_tele.frame_history_paused = paused ? 1 : 0;
#else
    (void)paused;
#endif
}

function B8
Tele_IsFrameHistoryPaused(void)
{
#if TELE_FRAME_HISTORY_ENABLE
    return g_tele.frame_history_paused;
#else
    return false;
#endif
}

function U32
Tele_GetFrameRecordCount(void)
{
#if TELE_FRAME_HISTORY_ENABLE
    return g_tele.frame_history_count;
#else
    return 0;
#endif
}

function const Tele_FrameRecord *
Tele_GetFrameRecord(U32 age)
{
#if TELE_FRAME_HISTORY_ENABLE
    if(age >= g_tele.frame_history_count)
    {
        return null;
    }

    U32 slot = (g_tele.frame_history_head + TELE_FRAME_HISTORY - 1 - age) % TELE_FRAME_HISTORY;
    const Tele_FrameRecord *record = &g_tele.frame_history[slot];

    return record->valid ? record : null;
#else
    (void)age;
    return null;
#endif
}

function const Tele_FrameRecord *
Tele_GetFrameRecordByIndex(U64 index)
{
#if TELE_FRAME_HISTORY_ENABLE
    for(U32 age = 0; age < g_tele.frame_history_count; age += 1)
    {
        const Tele_FrameRecord *record = Tele_GetFrameRecord(age);
        if(record && record->index == index)
        {
            return record;
        }
    }
#else
    (void)index;
#endif

    return null;
}

function F64
Tele_GetLastInclusiveMs(const char *name)
{
    S32 index = Tele_FindEntry(name);
    if(index < 0)
    {
        return 0.0;
    }

    return g_tele.entries[index].last_incl_ms;
}

function F64
Tele_GetAvgFps(void)
{
    return g_tele.frame_stats.avg_fps;
}

function B8
Tele_IsCapturing(void)
{
    return g_tele.capture_active;
}

function B8
Tele_IsCaptureBusy(void)
{
    B8 busy = (g_tele.capture_pending || g_tele.capture_active) ? true : false;
    return busy;
}

function U32
Tele_GetCaptureFramesLeft(void)
{
    if(!g_tele.capture_active || g_tele.capture_done >= g_tele.capture_target)
    {
        return 0;
    }

    return g_tele.capture_target - g_tele.capture_done;
}

function const char *
Tele_GetLastCapturePath(void)
{
    return g_tele.last_capture_path;
}

function const Tele_Diagnostics *
Tele_GetDiagnostics(void)
{
    return &g_tele.diagnostics;
}

#else // TELE_ENABLE

#define Tele_PushFunc() ((void)0)
#define Tele_PopFunc() ((void)0)
#define Tele_PushScope(name) ((void)0)
#define Tele_PopScope() ((void)0)

function void Tele_Init(void) {}

function void Tele_FrameBegin(void) {}
function void Tele_FrameAbort(void) {}
function void Tele_FrameEnd(void) {}

function void Tele_StartupBegin(void) {}
function void Tele_StartupEnd(void) {}
function void Tele_ShutdownBegin(void) {}
function void Tele_ShutdownEnd(void) {}

function void Tele_CaptureRequest(U32 frames) { (void)frames; }
function void Tele_Reset(void) {}

function U32 Tele_GetEntryCount(void) { return 0; }
function B8 Tele_GetEntryStats(U32 index, Tele_EntryStats *out)
{
    (void)index;
    (void)out;
    return false;
}

function const Tele_FrameStats *Tele_GetFrameStats(void)
{
    static Tele_FrameStats zero_stats = {};
    return &zero_stats;
}

function void Tele_FrameSetCounters(U64 draw_calls, U64 commands, U64 vertices)
{
    (void)draw_calls;
    (void)commands;
    (void)vertices;
}

function void Tele_SetFrameHistoryPaused(B8 paused) { (void)paused; }
function B8 Tele_IsFrameHistoryPaused(void) { return false; }
function U32 Tele_GetFrameRecordCount(void) { return 0; }
function const Tele_FrameRecord *Tele_GetFrameRecord(U32 age) { (void)age; return null; }
function const Tele_FrameRecord *Tele_GetFrameRecordByIndex(U64 index) { (void)index; return null; }
function F64 Tele_GetLastInclusiveMs(const char *name) { (void)name; return 0.0; }
function F64 Tele_GetAvgFps(void) { return 0.0; }
function B8 Tele_IsCapturing(void) { return false; }
function B8 Tele_IsCaptureBusy(void) { return false; }
function U32 Tele_GetCaptureFramesLeft(void) { return 0; }
function const char *Tele_GetLastCapturePath(void) { return ""; }

function const Tele_Diagnostics *Tele_GetDiagnostics(void)
{
    static Tele_Diagnostics zero_diag = {};
    return &zero_diag;
}

#endif // TELE_ENABLE
