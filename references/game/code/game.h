#pragma once

// Dungeon Keeper-style MVP.
//
// 256x256 grid, flat colored quads (font atlas white texel) and one melee unit
// type. The whole world and the HUD share a single R_DrawList / texture, so the
// existing D3D11 batcher and UI framework are reused as-is.
//
// Systems in this file:
//   - procedural map (rooms, corridors, gold veins, mother stone)
//   - per-cell territory ownership (incremental claim BFS)
//   - buildings with footprints, costs and production roles
//   - one melee unit type with a small state machine
//   - A* pathfinding on the grid
//   - enemy waves from a second portal
//   - 2D camera, culling, world render and HUD

#include "base.h"
#include "render2d.h"
#include "ui.h"

//
// CONFIG
//

#define GAME_GRID_W 256
#define GAME_GRID_H 256
#define GAME_GRID_CELLS (GAME_GRID_W * GAME_GRID_H)

#define GAME_TILE_PX 24.0f
#define GAME_ZOOM_MIN 0.5f
#define GAME_ZOOM_MAX 3.0f

#define GAME_MAX_BUILDINGS 128
#define GAME_MAX_UNITS 512
#define GAME_MAX_PATH 256
#define GAME_MAX_SELECTED 64
#define GAME_CLAIM_QUEUE 4096

#define GAME_TICK_HZ 20
#define GAME_TICK_DT (1.0f / (F32)GAME_TICK_HZ)

#define GAME_HUD_W 320.0f
#define GAME_HUD_X ((F32)INTERNAL_WIDTH - GAME_HUD_W)

#define GAME_MINIMAP_SIZE 168.0f
#define GAME_MINIMAP_MARGIN 12.0f
#define GAME_MINIMAP_BLOCK 4

#define GAME_PLAYER_NONE 0
#define GAME_PLAYER_HUMAN 1
#define GAME_PLAYER_ENEMY 2

#define GAME_UNIT_RANGE 1.15f
#define GAME_UNIT_AGGRO 4.5f
#define GAME_ENEMY_AGGRO 7.0f

#define GAME_RECRUIT_GOLD 50.0f
#define GAME_RECRUIT_FOOD 10.0f
#define GAME_WORKER_GOLD 25.0f
#define GAME_WORKER_FOOD 5.0f
#define GAME_DIG_SECONDS 1.0f
#define GAME_MINE_RATE 6.0f

// GameCell.flags
#define GAME_CELL_FLAG_DIG          0x01
#define GAME_CELL_FLAG_DIG_RESERVED 0x02
#define GAME_CELL_FLAG_DIG_BLOCKED  0x04
#define GAME_CELL_FLAG_CLAIM_VISIT  0x80

//
// COLORS (display space; the 2D pipeline writes straight to UNORM)
//

#define GAME_COL_DIRT        V4(0.36f, 0.18f, 0.13f, 1.0f)
#define GAME_COL_WALL        V4(0.17f, 0.18f, 0.20f, 1.0f)
#define GAME_COL_GOLD        V4(0.90f, 0.72f, 0.22f, 1.0f)
#define GAME_COL_MOTHER      V4(0.08f, 0.15f, 0.34f, 1.0f)
#define GAME_COL_FLOOR       V4(0.78f, 0.42f, 0.18f, 1.0f)
#define GAME_COL_CLAIM_HUMAN V4(0.52f, 0.25f, 0.08f, 1.0f)
#define GAME_COL_CLAIM_ENEMY V4(0.46f, 0.10f, 0.10f, 1.0f)

#define GAME_COL_BUILDING    V4(0.16f, 0.40f, 0.85f, 1.0f)
#define GAME_COL_BUILDING_HI V4(0.22f, 0.52f, 0.98f, 1.0f)
#define GAME_COL_UNIT_HUMAN  V4(0.58f, 0.86f, 1.00f, 1.0f)
#define GAME_COL_UNIT_ENEMY  V4(0.95f, 0.32f, 0.26f, 1.0f)
#define GAME_COL_WORKER      V4(0.98f, 0.82f, 0.28f, 1.0f)
#define GAME_COL_DIG         V4(0.95f, 0.85f, 0.30f, 0.95f)

#define GAME_COL_PANEL       V4(0.095f, 0.105f, 0.130f, 0.98f)
#define GAME_COL_BUTTON      V4(0.155f, 0.175f, 0.215f, 1.0f)
#define GAME_COL_BUTTON_DIM  V4(0.110f, 0.120f, 0.145f, 1.0f)
#define GAME_COL_BORDER      V4(0.255f, 0.290f, 0.345f, 1.0f)
#define GAME_COL_TEXT        V4(0.880f, 0.910f, 0.950f, 1.0f)
#define GAME_COL_DIM         V4(0.520f, 0.570f, 0.650f, 1.0f)
#define GAME_COL_ACCENT      V4(0.30f, 0.78f, 0.96f, 1.0f)
#define GAME_COL_ARMED       V4(0.145f, 0.315f, 0.410f, 1.0f)
#define GAME_COL_OK          V4(0.35f, 0.85f, 0.45f, 1.0f)
#define GAME_COL_BAD         V4(0.95f, 0.32f, 0.26f, 1.0f)

//
// TYPES
//

enum GameCellKind : U8
{
    GameCell_Dirt = 0,
    GameCell_Wall,
    GameCell_Gold,
    GameCell_Mother,
    GameCell_Floor,
};

enum GameBuildingKind : U8
{
    GameBuilding_Treasury = 0,
    GameBuilding_Camp,
    GameBuilding_Hatchery,
    GameBuilding_Library,
    GameBuilding_Portal,
    GameBuilding_KindCount,
};

enum GameUnitState : U8
{
    GameUnit_Idle = 0,
    GameUnit_Move,
    GameUnit_Attack,
    GameUnit_Dig,
    GameUnit_Mine,
};

enum GameUnitKind : U8
{
    GameUnitKind_Melee = 0,
    GameUnitKind_Worker = 1,
};

enum GameTargetKind : U8
{
    GameTarget_None = 0,
    GameTarget_Unit,
    GameTarget_Building,
};

enum GameResult : U8
{
    GameResult_None = 0,
    GameResult_Win,
    GameResult_Lose,
};

struct GameCell
{
    U8 kind;
    U8 owner;    // 0 none, 1 player, 2 enemy
    U8 flags;    // transient BFS visited bit
    U8 pad;
    U16 building; // index+1, 0 = free
    U16 pad2;
    F32 gold;     // remaining gold on a vein
};

struct GameBuildingDef
{
    const char *label;
    const char *name;
    U8 w;
    U8 h;
    U32 cost;
    F32 max_hp;
};

struct GameBuilding
{
    B8 used;
    U8 kind;
    U8 owner;
    U8 pad;
    U16 x;
    U16 y;
    U16 pad2;
    F32 hp;
    F32 max_hp;
    F32 flash;
    F32 anim;
};

struct GameUnit
{
    B8 used;
    U8 owner;
    U8 state;
    U8 kind;
    U16 target_kind;
    U16 target_index;
    U16 path_len;
    U16 path_index;
    S32 dig_target; // cell index, -1 = none
    F32 x;
    F32 y;
    F32 facing;
    F32 hp;
    F32 max_hp;
    F32 damage;
    F32 speed;
    F32 range;
    F32 attack_rate;
    F32 attack_timer;
    F32 repath_timer;
    F32 retarget_timer;
    F32 dig_timer;
    F32 dig_scan_timer;
    F32 flash;
    U16 path[GAME_MAX_PATH];
};

struct GamePlayer
{
    B8 alive;
    U8 pad[3];
    F32 gold;
    F32 food;
    F32 research;
    U32 kills;
};

struct GameCamera
{
    F32 x;
    F32 y;
    F32 zoom;
};

struct GameHeapEntry
{
    U32 node;
    F32 f;
};

struct GameAStar
{
    U8 *closed;
    S32 *parent;
    F32 *g;
    GameHeapEntry *heap;
    U32 heap_count;
    U32 heap_cap;
    S32 *path_tmp;
};

struct GameFlowField
{
    U32 *dist;
    U32 *queue;
    B8 valid;
    B8 dirty;
    F32 timer;
};

struct GameState
{
    B8 inited;
    B8 paused;
    B8 debug_paths;
    B8 minimap;
    U8 result;

    F32 accum;
    F32 wave_timer;
    F32 message_t;
    char message[160];

    U32 seed;
    U32 wave_number;
    U32 time_scale;

    GameCell *cells;
    GameBuilding buildings[GAME_MAX_BUILDINGS];
    GameUnit units[GAME_MAX_UNITS];
    GamePlayer players[3];
    GameCamera cam;
    GameAStar astar;
    GameFlowField flow;

    // dig orders
    S32 *dig_jobs;
    U32 dig_job_count;

    U16 selected_units[GAME_MAX_SELECTED];
    U32 selected_count;
    U16 selected_building; // index+1

    S32 build_kind; // GameBuildingKind or -1
    B8 dig_mode;
    B8 drag_active;
    B8 dig_drag_active;
    B8 dig_erase;
    Vec2F32 drag_start;
    Vec2F32 drag_end;

    F32 order_x;
    F32 order_y;
    F32 order_t;

    S32 player_start_x;
    S32 player_start_y;
    S32 enemy_start_x;
    S32 enemy_start_y;

    // scratch for the claim BFS
    S32 claim_x[GAME_CLAIM_QUEUE];
    S32 claim_y[GAME_CLAIM_QUEUE];
    S32 claim_d[GAME_CLAIM_QUEUE];
};

global_var GameState g_game = {};

global_var GameBuildingDef game_building_defs[GameBuilding_KindCount] =
{
    {"T",  "Tesoreria",   2, 2, 150, 300.0f},
    {"Ca", "Campamento",  2, 2, 200, 260.0f},
    {"Co", "Comedor",     2, 2, 150, 220.0f},
    {"L",  "Laboratorio", 2, 2, 250, 220.0f},
    {"P",  "Portal",      3, 3, 500, 600.0f},
};

//
// SMALL HELPERS
//

function void Game_Message(const char *fmt, ...);
function B8 Game_Recruit(U8 owner, U8 kind);

function S32
Game_Idx(S32 x, S32 y)
{
    return y * GAME_GRID_W + x;
}

function B8
Game_InBounds(S32 x, S32 y)
{
    return x >= 0 && y >= 0 && x < GAME_GRID_W && y < GAME_GRID_H;
}

function GameCell *
Game_CellAt(S32 x, S32 y)
{
    if(!Game_InBounds(x, y))
    {
        return null;
    }
    return &g_game.cells[Game_Idx(x, y)];
}

function B8
Game_CellPassable(S32 x, S32 y)
{
    GameCell *c = Game_CellAt(x, y);
    return c && c->kind == GameCell_Floor && c->building == 0;
}

function S32
Game_NearestPassableCell(S32 cx, S32 cy, S32 max_radius)
{
    if(Game_CellPassable(cx, cy))
    {
        return Game_Idx(cx, cy);
    }

    for(S32 r = 1; r <= max_radius; r += 1)
    {
        for(S32 dy = -r; dy <= r; dy += 1)
        {
            for(S32 dx = -r; dx <= r; dx += 1)
            {
                if(MaxS32(abs(dx), abs(dy)) != r)
                {
                    continue;
                }

                S32 x = cx + dx;
                S32 y = cy + dy;

                if(Game_CellPassable(x, y))
                {
                    return Game_Idx(x, y);
                }
            }
        }
    }

    return -1;
}

function U32
Game_CountBuilding(U8 owner, U8 kind)
{
    U32 count = 0;

    for(S32 i = 0; i < GAME_MAX_BUILDINGS; i += 1)
    {
        GameBuilding *b = &g_game.buildings[i];
        if(b->used && b->owner == owner && b->kind == kind)
        {
            count += 1;
        }
    }

    return count;
}

function U32
Game_PopCount(U8 owner)
{
    U32 count = 0;

    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        GameUnit *u = &g_game.units[i];
        if(u->used && u->owner == owner)
        {
            count += 1;
        }
    }

    return count;
}

function F32
Game_GoldCap(U8 owner)
{
    return 500.0f + 1000.0f * (F32)Game_CountBuilding(owner, GameBuilding_Treasury);
}

function F32
Game_FoodCap(U8 owner)
{
    return 50.0f + 25.0f * (F32)Game_CountBuilding(owner, GameBuilding_Hatchery);
}

function U32
Game_PopCap(U8 owner)
{
    return 5 + 5 * Game_CountBuilding(owner, GameBuilding_Camp);
}

function F32
Game_DamageMultiplier(U8 owner)
{
    F32 research = g_game.players[owner].research;
    F32 bonus = Floor(research / 100.0f) * 0.10f;
    return 1.0f + Min(1.0f, bonus);
}

function const char *
Game_UnitStateName(U8 state)
{
    switch(state)
    {
        case GameUnit_Move:   return "Moviendo";
        case GameUnit_Attack: return "Atacando";
        case GameUnit_Dig:    return "Excavando";
        case GameUnit_Mine:   return "Minando";
        default:              return "Idle";
    }
}

function const char *
Game_UnitKindName(U8 kind)
{
    return (kind == GameUnitKind_Worker) ? "Trabajador" : "Melee";
}

//
// RNG (deterministic map generation)
//

struct GameRng
{
    U64 state;
};

function U64
Game_RandU64(GameRng *rng)
{
    U64 x = rng->state;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng->state = x;
    return x * 2685821657736338717ull;
}

function U32
Game_RandRange(GameRng *rng, U32 lo, U32 hi)
{
    if(hi <= lo)
    {
        return lo;
    }
    return lo + (U32)(Game_RandU64(rng) % (U64)(hi - lo + 1));
}

function void
Game_Message(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    vsnprintf(g_game.message, sizeof(g_game.message), fmt, args);
    va_end(args);
    g_game.message_t = 3.0f;
}

//
// MAP GENERATION
//

struct GameRoom
{
    S32 x;
    S32 y;
    S32 w;
    S32 h;
};

function void
Game_SetCellKind(S32 x, S32 y, U8 kind)
{
    GameCell *c = Game_CellAt(x, y);
    if(!c)
    {
        return;
    }

    c->kind = kind;
    c->building = 0;
    c->gold = 0;
    c->owner = 0;
    c->flags = 0;
    c->pad2 = 0;
}

function void
Game_CarveRect(S32 x, S32 y, S32 w, S32 h, U8 kind)
{
    for(S32 yy = y; yy < y + h; yy += 1)
    {
        for(S32 xx = x; xx < x + w; xx += 1)
        {
            Game_SetCellKind(xx, yy, kind);
        }
    }
}

function void
Game_PaintBlob(S32 x, S32 y, S32 w, S32 h, U8 kind, GameRng *rng)
{
    for(S32 yy = y; yy < y + h; yy += 1)
    {
        for(S32 xx = x; xx < x + w; xx += 1)
        {
            GameCell *c = Game_CellAt(xx, yy);
            if(!c || c->kind != GameCell_Dirt)
            {
                continue;
            }

            c->kind = kind;
            if(kind == GameCell_Gold)
            {
                c->gold = 40.0f + (F32)Game_RandRange(rng, 0, 39);
                c->pad2 = (U16)c->gold; // initial amount for the mining bar
            }
        }
    }
}

function void
Game_CarveCorridor(S32 x0, S32 y0, S32 x1, S32 y1, S32 width)
{
    S32 half = MaxS32(0, width / 2);

    S32 xa = MinS32(x0, x1);
    S32 xb = MaxS32(x0, x1);
    for(S32 x = xa; x <= xb; x += 1)
    {
        for(S32 dy = -half; dy <= half; dy += 1)
        {
            Game_SetCellKind(x, y0 + dy, GameCell_Floor);
        }
    }

    S32 ya = MinS32(y0, y1);
    S32 yb = MaxS32(y0, y1);
    for(S32 y = ya; y <= yb; y += 1)
    {
        for(S32 dx = -half; dx <= half; dx += 1)
        {
            Game_SetCellKind(x1 + dx, y, GameCell_Floor);
        }
    }
}

function void
Game_GenerateMap(U32 seed)
{
    GameRng rng = {};
    rng.state = ((U64)seed << 32) ^ 0x9E3779B97F4A7C15ull;

    // fill with dirt
    for(S32 y = 0; y < GAME_GRID_H; y += 1)
    {
        for(S32 x = 0; x < GAME_GRID_W; x += 1)
        {
            GameCell *c = &g_game.cells[Game_Idx(x, y)];
            c->kind = GameCell_Dirt;
            c->owner = 0;
            c->flags = 0;
            c->building = 0;
            c->gold = 0.0f;
        }
    }

    // impenetrable border
    for(S32 y = 0; y < GAME_GRID_H; y += 1)
    {
        for(S32 x = 0; x < GAME_GRID_W; x += 1)
        {
            if(x < 2 || y < 2 || x >= GAME_GRID_W - 2 || y >= GAME_GRID_H - 2)
            {
                Game_SetCellKind(x, y, GameCell_Wall);
            }
        }
    }

    GameRoom rooms[] =
    {
        { 22, 120, 18, 14 }, // player start
        { 72,  46, 14, 12 },
        { 72, 198, 14, 12 },
        { 124, 122, 16, 12 }, // center
        { 176,  46, 14, 12 },
        { 176, 198, 14, 12 },
        { 214, 120, 18, 14 }, // enemy start
    };
    S32 room_count = (S32)ArrayCount(rooms);

    for(S32 i = 0; i < room_count; i += 1)
    {
        Game_CarveRect(rooms[i].x, rooms[i].y, rooms[i].w, rooms[i].h, GameCell_Floor);
    }

    // connections (loops so units have alternate routes)
    S32 links[][2] =
    {
        {0, 1}, {0, 2}, {1, 3}, {2, 3},
        {3, 4}, {3, 5}, {4, 6}, {5, 6},
    };

    for(S32 i = 0; i < (S32)ArrayCount(links); i += 1)
    {
        GameRoom *a = &rooms[links[i][0]];
        GameRoom *b = &rooms[links[i][1]];
        S32 ax = a->x + a->w / 2;
        S32 ay = a->y + a->h / 2;
        S32 bx = b->x + b->w / 2;
        S32 by = b->y + b->h / 2;
        Game_CarveCorridor(ax, ay, bx, by, 3);
    }

    // gold veins: always one on the inner side of the start rooms, then random
    for(S32 i = 0; i < room_count; i += 1)
    {
        for(S32 k = 0; k < 2; k += 1)
        {
            GameRoom *r = &rooms[i];
            U32 side;

            if(i == 0 && k == 0)
            {
                side = 1; // player: gold to the right (toward the dungeon)
            }
            else if(i == room_count - 1 && k == 0)
            {
                side = 0; // enemy: gold to the left
            }
            else
            {
                side = Game_RandRange(&rng, 0, 3);
            }

            S32 bx = 0;
            S32 by = 0;
            S32 bw = 3;
            S32 bh = 3;

            if(side == 0) // left
            {
                bw = 4;
                bx = r->x - 4;
                by = r->y + 2 + (S32)Game_RandRange(&rng, 0, (U32)MaxS32(1, r->h - 6));
            }
            else if(side == 1) // right
            {
                bw = 4;
                bx = r->x + r->w;
                by = r->y + 2 + (S32)Game_RandRange(&rng, 0, (U32)MaxS32(1, r->h - 6));
            }
            else if(side == 2) // top
            {
                bh = 4;
                by = r->y - 4;
                bx = r->x + 2 + (S32)Game_RandRange(&rng, 0, (U32)MaxS32(1, r->w - 6));
            }
            else // bottom
            {
                bh = 4;
                by = r->y + r->h;
                bx = r->x + 2 + (S32)Game_RandRange(&rng, 0, (U32)MaxS32(1, r->w - 6));
            }

            Game_PaintBlob(bx, by, bw, bh, GameCell_Gold, &rng);
        }
    }

    // mother stone: a dark blue deposit next to the central room
    Game_PaintBlob(rooms[3].x + rooms[3].w / 2 - 3,
                   rooms[3].y - 7,
                   6, 4, GameCell_Mother, &rng);

    // portal anchors (top-left of the 3x3 footprint)
    g_game.player_start_x = rooms[0].x + rooms[0].w / 2 - 1;
    g_game.player_start_y = rooms[0].y + rooms[0].h / 2 - 1;
    g_game.enemy_start_x = rooms[room_count - 1].x + rooms[room_count - 1].w / 2 - 1;
    g_game.enemy_start_y = rooms[room_count - 1].y + rooms[room_count - 1].h / 2 - 1;
}

//
// TERRITORY
//

function void
Game_ClaimFloorCell(S32 x, S32 y, U8 owner)
{
    GameCell *c = Game_CellAt(x, y);
    if(!c || c->kind != GameCell_Floor)
    {
        return;
    }

    if(c->owner == GAME_PLAYER_NONE || c->owner == owner)
    {
        c->owner = owner;
    }
}

// Claims the walkable floor reachable from the given footprint within radius.
// Gold veins directly adjacent to claimed floor become owned too, but they do
// not extend the walkable flood fill.
function void
Game_ClaimRect(U8 owner, S32 x, S32 y, S32 w, S32 h, S32 radius)
{
    S32 head = 0;
    S32 tail = 0;

    for(S32 yy = y; yy < y + h; yy += 1)
    {
        for(S32 xx = x; xx < x + w; xx += 1)
        {
            GameCell *c = Game_CellAt(xx, yy);
            if(!c || c->kind != GameCell_Floor || (c->flags & 0x80))
            {
                continue;
            }

            if(c->owner != GAME_PLAYER_NONE && c->owner != owner)
            {
                continue;
            }

            if(tail < GAME_CLAIM_QUEUE)
            {
                c->flags |= 0x80;
                g_game.claim_x[tail] = xx;
                g_game.claim_y[tail] = yy;
                g_game.claim_d[tail] = 0;
                tail += 1;
            }
        }
    }

    static const S32 dx[4] = {1, -1, 0, 0};
    static const S32 dy[4] = {0, 0, 1, -1};

    while(head < tail)
    {
        S32 cx = g_game.claim_x[head];
        S32 cy = g_game.claim_y[head];
        S32 d = g_game.claim_d[head];
        head += 1;

        GameCell *c = Game_CellAt(cx, cy);
        if(!c || c->kind != GameCell_Floor)
        {
            continue;
        }

        Game_ClaimFloorCell(cx, cy, owner);

        // adjacent gold veins get claimed by the owner of the floor tile
        for(S32 i = 0; i < 4; i += 1)
        {
            GameCell *n = Game_CellAt(cx + dx[i], cy + dy[i]);
            if(n && n->kind == GameCell_Gold &&
               (n->owner == GAME_PLAYER_NONE || n->owner == owner))
            {
                n->owner = owner;
            }
        }

        if(d >= radius)
        {
            continue;
        }

        for(S32 i = 0; i < 4; i += 1)
        {
            S32 nx = cx + dx[i];
            S32 ny = cy + dy[i];
            GameCell *n = Game_CellAt(nx, ny);
            if(!n || n->kind != GameCell_Floor || (n->flags & 0x80))
            {
                continue;
            }

            if(n->owner != GAME_PLAYER_NONE && n->owner != owner)
            {
                continue;
            }

            if(tail < GAME_CLAIM_QUEUE)
            {
                n->flags |= 0x80;
                g_game.claim_x[tail] = nx;
                g_game.claim_y[tail] = ny;
                g_game.claim_d[tail] = d + 1;
                tail += 1;
            }
        }
    }

    // clear the transient visited bits
    for(S32 i = 0; i < tail; i += 1)
    {
        GameCell *c = Game_CellAt(g_game.claim_x[i], g_game.claim_y[i]);
        if(c)
        {
            c->flags &= (U8)~0x80;
        }
    }
}

//
// PATHFINDING (A*)
//

function F32
Game_Heuristic(S32 x0, S32 y0, S32 x1, S32 y1)
{
    F32 dx = Abs((F32)(x1 - x0));
    F32 dy = Abs((F32)(y1 - y0));
    return Max(dx, dy) + 0.41421356f * Min(dx, dy);
}

function void
Game_HeapPush(GameAStar *a, U32 node, F32 f)
{
    if(a->heap_count >= a->heap_cap)
    {
        return;
    }

    U32 i = a->heap_count;
    a->heap_count += 1;

    while(i > 0)
    {
        U32 p = (i - 1) / 2;
        if(a->heap[p].f <= f)
        {
            break;
        }
        a->heap[i] = a->heap[p];
        i = p;
    }

    a->heap[i].node = node;
    a->heap[i].f = f;
}

function U32
Game_HeapPop(GameAStar *a, F32 *f_out)
{
    GameHeapEntry top = a->heap[0];
    a->heap_count -= 1;

    if(a->heap_count > 0)
    {
        GameHeapEntry last = a->heap[a->heap_count];
        U32 i = 0;

        for(;;)
        {
            U32 l = i * 2 + 1;
            U32 r = l + 1;
            U32 m = i;

            if(l < a->heap_count && a->heap[l].f < a->heap[m].f)
            {
                m = l;
            }
            if(r < a->heap_count && a->heap[r].f < a->heap[m].f)
            {
                m = r;
            }
            if(m == i)
            {
                break;
            }

            a->heap[i] = a->heap[m];
            i = m;
        }

        a->heap[i] = last;
    }

    *f_out = top.f;
    return top.node;
}

function B8
Game_Pathfind(S32 sx, S32 sy, S32 gx, S32 gy, U16 *path, U16 *path_len, U16 max_len)
{
    *path_len = 0;

    if(!Game_CellPassable(sx, sy) || !Game_CellPassable(gx, gy))
    {
        return false;
    }

    if(sx == gx && sy == gy)
    {
        return true;
    }

    GameAStar *a = &g_game.astar;
    Platform_MemSet(a->closed, 0, GAME_GRID_CELLS);
    Platform_MemSet(a->parent, 0xFF, GAME_GRID_CELLS * sizeof(S32));
    a->heap_count = 0;

    S32 start = Game_Idx(sx, sy);
    S32 goal = Game_Idx(gx, gy);

    a->parent[start] = -2;
    a->g[start] = 0.0f;
    Game_HeapPush(a, (U32)start, Game_Heuristic(sx, sy, gx, gy));

    static const S32 ndx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static const S32 ndy[8] = {0, 0, 1, -1, 1, -1, 1, -1};

    B8 found = false;

    while(a->heap_count > 0)
    {
        F32 f = 0.0f;
        U32 node = Game_HeapPop(a, &f);

        if(a->closed[node])
        {
            continue;
        }

        a->closed[node] = 1;

        if((S32)node == goal)
        {
            found = true;
            break;
        }

        S32 nx = (S32)node % GAME_GRID_W;
        S32 ny = (S32)node / GAME_GRID_W;

        for(S32 k = 0; k < 8; k += 1)
        {
            S32 tx = nx + ndx[k];
            S32 ty = ny + ndy[k];

            if(!Game_InBounds(tx, ty) || !Game_CellPassable(tx, ty))
            {
                continue;
            }

            // no diagonal corner cutting
            if(ndx[k] != 0 && ndy[k] != 0)
            {
                if(!Game_CellPassable(nx + ndx[k], ny) ||
                   !Game_CellPassable(nx, ny + ndy[k]))
                {
                    continue;
                }
            }

            S32 t = Game_Idx(tx, ty);
            if(a->closed[t])
            {
                continue;
            }

            F32 step = (ndx[k] != 0 && ndy[k] != 0) ? 1.41421356f : 1.0f;
            F32 ng = a->g[node] + step;

            if(a->parent[t] == -1 || ng < a->g[t])
            {
                a->parent[t] = (S32)node;
                a->g[t] = ng;
                Game_HeapPush(a, (U32)t, ng + Game_Heuristic(tx, ty, gx, gy));
            }
        }
    }

    if(!found)
    {
        return false;
    }

    S32 count = 0;
    S32 cur = goal;

    while(cur != start && count < GAME_GRID_CELLS)
    {
        a->path_tmp[count] = cur;
        count += 1;
        cur = a->parent[cur];

        if(cur < 0)
        {
            return false;
        }
    }

    if(cur != start)
    {
        return false;
    }

    S32 copy = MinS32(count, (S32)max_len);
    for(S32 i = 0; i < copy; i += 1)
    {
        path[i] = (U16)a->path_tmp[count - 1 - i];
    }

    *path_len = (U16)copy;
    return copy > 0;
}

// Nearest passable cell in the rings around a rectangle. Used to path to a
// building footprint (which is impassable).
function S32
Game_FindGoalNearRect(S32 bx, S32 by, S32 bw, S32 bh, F32 ux, F32 uy)
{
    S32 best = -1;
    F32 best_d2 = 1e30f;

    for(S32 margin = 1; margin <= 4; margin += 1)
    {
        for(S32 y = by - margin; y < by + bh + margin; y += 1)
        {
            for(S32 x = bx - margin; x < bx + bw + margin; x += 1)
            {
                if(x >= bx && x < bx + bw && y >= by && y < by + bh)
                {
                    continue;
                }

                if(!Game_CellPassable(x, y))
                {
                    continue;
                }

                F32 dx = (F32)x + 0.5f - ux;
                F32 dy = (F32)y + 0.5f - uy;
                F32 d2 = dx * dx + dy * dy;

                if(d2 < best_d2)
                {
                    best_d2 = d2;
                    best = Game_Idx(x, y);
                }
            }
        }

        if(best >= 0)
        {
            return best;
        }
    }

    return -1;
}

//
// BUILDINGS
//

function S32
Game_FindPortal(U8 owner)
{
    for(S32 i = 0; i < GAME_MAX_BUILDINGS; i += 1)
    {
        GameBuilding *b = &g_game.buildings[i];
        if(b->used && b->owner == owner && b->kind == GameBuilding_Portal)
        {
            return i;
        }
    }

    return -1;
}

function GameBuilding *
Game_BuildingAtCell(S32 x, S32 y)
{
    GameCell *c = Game_CellAt(x, y);
    if(!c || c->building == 0)
    {
        return null;
    }

    S32 index = (S32)c->building - 1;
    if(index < 0 || index >= GAME_MAX_BUILDINGS || !g_game.buildings[index].used)
    {
        return null;
    }

    return &g_game.buildings[index];
}

function S32
Game_AddBuilding(U8 owner, U8 kind, S32 x, S32 y)
{
    S32 slot = -1;

    for(S32 i = 0; i < GAME_MAX_BUILDINGS; i += 1)
    {
        if(!g_game.buildings[i].used)
        {
            slot = i;
            break;
        }
    }

    if(slot < 0 || kind >= GameBuilding_KindCount)
    {
        return -1;
    }

    GameBuildingDef *def = &game_building_defs[kind];

    for(S32 yy = y; yy < y + def->h; yy += 1)
    {
        for(S32 xx = x; xx < x + def->w; xx += 1)
        {
            GameCell *c = Game_CellAt(xx, yy);
            if(!c || c->kind != GameCell_Floor || c->building != 0)
            {
                return -1;
            }
        }
    }

    GameBuilding *b = &g_game.buildings[slot];
    Platform_MemZero(b, sizeof(*b));
    b->used = true;
    b->kind = kind;
    b->owner = owner;
    b->x = (U16)x;
    b->y = (U16)y;
    b->hp = def->max_hp;
    b->max_hp = def->max_hp;
    b->flash = 0.0f;
    b->anim = (F32)(slot % 16) * 0.37f;

    for(S32 yy = y; yy < y + def->h; yy += 1)
    {
        for(S32 xx = x; xx < x + def->w; xx += 1)
        {
            GameCell *c = Game_CellAt(xx, yy);
            c->building = (U16)(slot + 1);
        }
    }

    g_game.flow.dirty = true;

    return slot;
}

function void
Game_DestroyBuilding(S32 index)
{
    if(index < 0 || index >= GAME_MAX_BUILDINGS)
    {
        return;
    }

    GameBuilding *b = &g_game.buildings[index];
    if(!b->used)
    {
        return;
    }

    GameBuildingDef *def = &game_building_defs[b->kind];

    for(S32 yy = b->y; yy < b->y + def->h; yy += 1)
    {
        for(S32 xx = b->x; xx < b->x + def->w; xx += 1)
        {
            GameCell *c = Game_CellAt(xx, yy);
            if(c && c->building == (U16)(index + 1))
            {
                c->building = 0;
            }
        }
    }

    b->used = false;
    g_game.flow.dirty = true;

    if(g_game.selected_building == (U16)(index + 1))
    {
        g_game.selected_building = 0;
    }

    Game_Message("%s destruido", def->name);
}

function B8
Game_CanPlace(U8 owner, U8 kind, S32 x, S32 y)
{
    if(kind >= GameBuilding_KindCount)
    {
        return false;
    }

    GameBuildingDef *def = &game_building_defs[kind];

    for(S32 yy = y; yy < y + def->h; yy += 1)
    {
        for(S32 xx = x; xx < x + def->w; xx += 1)
        {
            GameCell *c = Game_CellAt(xx, yy);
            if(!c || c->kind != GameCell_Floor || c->owner != owner || c->building != 0)
            {
                return false;
            }
        }
    }

    // units must be pushed out of the footprint first
    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        GameUnit *u = &g_game.units[i];
        if(!u->used)
        {
            continue;
        }

        S32 ux = (S32)Floor(u->x);
        S32 uy = (S32)Floor(u->y);
        if(ux >= x && ux < x + def->w && uy >= y && uy < y + def->h)
        {
            return false;
        }
    }

    return true;
}

function void
Game_PlacePlayerBuilding(U8 kind, S32 x, S32 y)
{
    if(g_game.result != GameResult_None || g_game.paused)
    {
        return;
    }

    if(kind >= GameBuilding_KindCount)
    {
        return;
    }

    GamePlayer *p = &g_game.players[GAME_PLAYER_HUMAN];
    GameBuildingDef *def = &game_building_defs[kind];

    if(p->gold < (F32)def->cost)
    {
        Game_Message("Oro insuficiente (%u)", def->cost);
        return;
    }

    if(!Game_CanPlace(GAME_PLAYER_HUMAN, kind, x, y))
    {
        Game_Message("No se puede construir ahi");
        return;
    }

    p->gold -= (F32)def->cost;
    S32 index = Game_AddBuilding(GAME_PLAYER_HUMAN, kind, x, y);

    if(index < 0)
    {
        p->gold += (F32)def->cost;
        Game_Message("Sin espacio para el edificio");
        return;
    }

    Game_ClaimRect(GAME_PLAYER_HUMAN, x, y, def->w, def->h, 5);
    Game_Message("%s construido", def->name);
}

//
// FLOW FIELD (shared long-range navigation for enemy waves)
//

function void
Game_FlowFieldRebuild(void)
{
    GameFlowField *flow = &g_game.flow;
    flow->valid = false;

    S32 portal = Game_FindPortal(GAME_PLAYER_HUMAN);
    if(portal < 0 || !flow->dist || !flow->queue)
    {
        return;
    }

    GameBuilding *b = &g_game.buildings[portal];
    GameBuildingDef *def = &game_building_defs[b->kind];

    for(S32 i = 0; i < GAME_GRID_CELLS; i += 1)
    {
        flow->dist[i] = 0xFFFFFFFFu;
    }

    U32 head = 0;
    U32 tail = 0;

    // seed the passable cells adjacent to the portal footprint
    for(S32 y = (S32)b->y - 1; y < (S32)b->y + (S32)def->h + 1; y += 1)
    {
        for(S32 x = (S32)b->x - 1; x < (S32)b->x + (S32)def->w + 1; x += 1)
        {
            if(x >= (S32)b->x && x < (S32)b->x + (S32)def->w &&
               y >= (S32)b->y && y < (S32)b->y + (S32)def->h)
            {
                continue;
            }

            if(!Game_CellPassable(x, y))
            {
                continue;
            }

            S32 index = Game_Idx(x, y);
            if(flow->dist[index] == 0xFFFFFFFFu)
            {
                flow->dist[index] = 0;
                flow->queue[tail] = (U32)index;
                tail += 1;
            }
        }
    }

    static const S32 ndx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static const S32 ndy[8] = {0, 0, 1, -1, 1, -1, 1, -1};

    while(head < tail)
    {
        U32 node = flow->queue[head];
        head += 1;

        S32 cx = (S32)node % GAME_GRID_W;
        S32 cy = (S32)node / GAME_GRID_W;
        U32 nd = flow->dist[node] + 1;

        for(S32 k = 0; k < 8; k += 1)
        {
            S32 tx = cx + ndx[k];
            S32 ty = cy + ndy[k];

            if(!Game_CellPassable(tx, ty))
            {
                continue;
            }

            if(ndx[k] != 0 && ndy[k] != 0)
            {
                if(!Game_CellPassable(cx + ndx[k], cy) ||
                   !Game_CellPassable(cx, cy + ndy[k]))
                {
                    continue;
                }
            }

            S32 index = Game_Idx(tx, ty);
            if(flow->dist[index] == 0xFFFFFFFFu)
            {
                flow->dist[index] = nd;
                if(tail < (U32)GAME_GRID_CELLS)
                {
                    flow->queue[tail] = (U32)index;
                    tail += 1;
                }
            }
        }
    }

    flow->valid = (tail > 0);
}

function void
Game_FlowFieldTick(F32 dt)
{
    GameFlowField *flow = &g_game.flow;
    flow->timer -= dt;

    if(flow->dirty || flow->timer <= 0.0f)
    {
        Game_FlowFieldRebuild();
        flow->timer = 1.0f;
        flow->dirty = false;
    }
}

function S32
Game_FlowFieldBestNeighbor(S32 cx, S32 cy)
{
    if(!g_game.flow.valid || !Game_CellPassable(cx, cy))
    {
        return -1;
    }

    U32 current = g_game.flow.dist[Game_Idx(cx, cy)];
    if(current == 0xFFFFFFFFu)
    {
        return -1;
    }

    static const S32 ndx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static const S32 ndy[8] = {0, 0, 1, -1, 1, -1, 1, -1};

    S32 best = -1;
    U32 best_dist = current;

    for(S32 k = 0; k < 8; k += 1)
    {
        S32 tx = cx + ndx[k];
        S32 ty = cy + ndy[k];

        if(!Game_CellPassable(tx, ty))
        {
            continue;
        }

        if(ndx[k] != 0 && ndy[k] != 0)
        {
            if(!Game_CellPassable(cx + ndx[k], cy) ||
               !Game_CellPassable(cx, cy + ndy[k]))
            {
                continue;
            }
        }

        U32 d = g_game.flow.dist[Game_Idx(tx, ty)];
        if(d < best_dist)
        {
            best_dist = d;
            best = Game_Idx(tx, ty);
        }
    }

    return best;
}

function B8
Game_UnitFollowFlow(GameUnit *u, F32 dt)
{
    S32 cx = (S32)Floor(u->x);
    S32 cy = (S32)Floor(u->y);
    S32 next = Game_FlowFieldBestNeighbor(cx, cy);

    if(next < 0)
    {
        return false;
    }

    F32 tx = (F32)(next % GAME_GRID_W) + 0.5f;
    F32 ty = (F32)(next / GAME_GRID_W) + 0.5f;
    F32 dx = tx - u->x;
    F32 dy = ty - u->y;
    F32 dist = sqrtf(dx * dx + dy * dy);

    if(dist < 0.0001f)
    {
        return false;
    }

    u->facing = atan2f(dy, dx);

    F32 step = u->speed * dt;
    if(dist <= step)
    {
        u->x = tx;
        u->y = ty;
    }
    else
    {
        u->x += (dx / dist) * step;
        u->y += (dy / dist) * step;
    }

    return true;
}

//
// UNITS
//

function B8
Game_CellHasUnit(S32 x, S32 y)
{
    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        GameUnit *u = &g_game.units[i];
        if(u->used && (S32)Floor(u->x) == x && (S32)Floor(u->y) == y)
        {
            return true;
        }
    }
    return false;
}

function S32
Game_FindFreeCellNear(S32 cx, S32 cy, S32 max_radius)
{
    for(S32 r = 0; r <= max_radius; r += 1)
    {
        for(S32 dy = -r; dy <= r; dy += 1)
        {
            for(S32 dx = -r; dx <= r; dx += 1)
            {
                if(r > 0 && MaxS32(abs(dx), abs(dy)) != r)
                {
                    continue;
                }

                S32 x = cx + dx;
                S32 y = cy + dy;

                if(Game_CellPassable(x, y) && !Game_CellHasUnit(x, y))
                {
                    return Game_Idx(x, y);
                }
            }
        }
    }

    return -1;
}

function S32
Game_SpawnUnit(U8 owner, U8 kind, S32 cx, S32 cy, F32 hp, F32 damage, F32 speed)
{
    S32 slot = -1;

    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        if(!g_game.units[i].used)
        {
            slot = i;
            break;
        }
    }

    if(slot < 0)
    {
        return -1;
    }

    S32 cell = Game_FindFreeCellNear(cx, cy, 5);
    if(cell < 0)
    {
        return -1;
    }

    GameUnit *u = &g_game.units[slot];
    Platform_MemZero(u, sizeof(*u));
    u->used = true;
    u->owner = owner;
    u->kind = kind;
    u->state = GameUnit_Idle;
    u->x = (F32)(cell % GAME_GRID_W) + 0.5f;
    u->y = (F32)(cell / GAME_GRID_W) + 0.5f;
    u->facing = (F32)(slot % 8) * 0.7f;
    u->hp = hp;
    u->max_hp = hp;
    u->damage = damage;
    u->speed = speed;
    u->range = (kind == GameUnitKind_Worker) ? 0.0f : GAME_UNIT_RANGE;
    u->attack_rate = (owner == GAME_PLAYER_HUMAN) ? 0.80f : 1.00f;
    u->attack_timer = 0.0f;
    u->repath_timer = 0.0f;
    u->retarget_timer = (F32)(slot % 8) * 0.05f;
    u->dig_target = -1;
    u->dig_timer = 0.0f;
    u->dig_scan_timer = (F32)(slot % 5) * 0.08f;
    u->flash = 0.0f;
    u->target_kind = GameTarget_None;
    u->target_index = 0;
    u->path_len = 0;
    u->path_index = 0;

    return slot;
}

function void
Game_UnitCancelDig(GameUnit *u)
{
    if(u->dig_target >= 0 && u->dig_target < GAME_GRID_CELLS)
    {
        GameCell *c = &g_game.cells[u->dig_target];
        c->flags &= (U8)~GAME_CELL_FLAG_DIG_RESERVED;
    }

    u->dig_target = -1;
    u->dig_timer = 0.0f;
}

function void
Game_KillUnit(S32 index, U8 killer_owner)
{
    if(index < 0 || index >= GAME_MAX_UNITS)
    {
        return;
    }

    GameUnit *u = &g_game.units[index];
    if(!u->used)
    {
        return;
    }

    if(u->kind == GameUnitKind_Worker)
    {
        Game_UnitCancelDig(u);
    }

    u->used = false;

    if(killer_owner == GAME_PLAYER_HUMAN)
    {
        GamePlayer *p = &g_game.players[GAME_PLAYER_HUMAN];
        p->kills += 1;
        p->gold = Min(Game_GoldCap(GAME_PLAYER_HUMAN), p->gold + 8.0f);
    }
}

function B8
Game_TargetValid(GameUnit *u)
{
    if(u->target_kind == GameTarget_Unit)
    {
        if(u->target_index >= GAME_MAX_UNITS)
        {
            return false;
        }
        GameUnit *t = &g_game.units[u->target_index];
        return t->used && t->owner != u->owner;
    }

    if(u->target_kind == GameTarget_Building)
    {
        if(u->target_index >= GAME_MAX_BUILDINGS)
        {
            return false;
        }
        GameBuilding *b = &g_game.buildings[u->target_index];
        return b->used && b->owner != u->owner;
    }

    return false;
}

function F32
Game_DistanceToTarget(GameUnit *u)
{
    if(u->target_kind == GameTarget_Unit)
    {
        GameUnit *t = &g_game.units[u->target_index];
        F32 dx = t->x - u->x;
        F32 dy = t->y - u->y;
        return sqrtf(dx * dx + dy * dy);
    }

    if(u->target_kind == GameTarget_Building)
    {
        GameBuilding *b = &g_game.buildings[u->target_index];
        GameBuildingDef *def = &game_building_defs[b->kind];
        F32 x0 = (F32)b->x;
        F32 y0 = (F32)b->y;
        F32 x1 = x0 + (F32)def->w;
        F32 y1 = y0 + (F32)def->h;

        F32 nx = Clamp(x0, u->x, x1);
        F32 ny = Clamp(y0, u->y, y1);
        F32 dx = nx - u->x;
        F32 dy = ny - u->y;
        return sqrtf(dx * dx + dy * dy);
    }

    return 1e9f;
}

function void
Game_TargetCenter(GameUnit *u, F32 *out_x, F32 *out_y)
{
    if(u->target_kind == GameTarget_Unit)
    {
        GameUnit *t = &g_game.units[u->target_index];
        *out_x = t->x;
        *out_y = t->y;
    }
    else if(u->target_kind == GameTarget_Building)
    {
        GameBuilding *b = &g_game.buildings[u->target_index];
        GameBuildingDef *def = &game_building_defs[b->kind];
        *out_x = (F32)b->x + (F32)def->w * 0.5f;
        *out_y = (F32)b->y + (F32)def->h * 0.5f;
    }
    else
    {
        *out_x = u->x;
        *out_y = u->y;
    }
}

function void
Game_AcquireTarget(GameUnit *u)
{
    S32 best = -1;
    F32 best_d2 = 1e30f;
    F32 unit_radius = (u->owner == GAME_PLAYER_ENEMY) ? GAME_ENEMY_AGGRO : GAME_UNIT_AGGRO;
    F32 unit_radius2 = unit_radius * unit_radius;

    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        GameUnit *t = &g_game.units[i];
        if(!t->used || t->owner == u->owner)
        {
            continue;
        }

        F32 dx = t->x - u->x;
        F32 dy = t->y - u->y;
        F32 d2 = dx * dx + dy * dy;

        if(d2 <= unit_radius2 && d2 < best_d2)
        {
            best_d2 = d2;
            best = i;
        }
    }

    if(best >= 0)
    {
        u->target_kind = GameTarget_Unit;
        u->target_index = (U16)best;
        u->path_len = 0;
        u->path_index = 0;
        u->repath_timer = 0.0f;
        return;
    }

    // Enemy waves navigate to the player portal via the shared flow field.
    if(u->owner == GAME_PLAYER_ENEMY)
    {
        S32 portal = Game_FindPortal(GAME_PLAYER_HUMAN);
        if(portal >= 0)
        {
            u->target_kind = GameTarget_Building;
            u->target_index = (U16)portal;
            u->path_len = 0;
            u->path_index = 0;
            u->repath_timer = 0.0f;
            return;
        }
    }

    best = -1;
    best_d2 = 1e30f;
    F32 building_radius = (u->owner == GAME_PLAYER_ENEMY) ? 1e9f : GAME_UNIT_AGGRO;
    F32 building_radius2 = building_radius * building_radius;

    for(S32 i = 0; i < GAME_MAX_BUILDINGS; i += 1)
    {
        GameBuilding *b = &g_game.buildings[i];
        if(!b->used || b->owner == u->owner)
        {
            continue;
        }

        GameBuildingDef *def = &game_building_defs[b->kind];
        F32 x0 = (F32)b->x;
        F32 y0 = (F32)b->y;
        F32 x1 = x0 + (F32)def->w;
        F32 y1 = y0 + (F32)def->h;
        F32 nx = Clamp(x0, u->x, x1);
        F32 ny = Clamp(y0, u->y, y1);
        F32 dx = nx - u->x;
        F32 dy = ny - u->y;
        F32 d2 = dx * dx + dy * dy;

        if(d2 <= building_radius2 && d2 < best_d2)
        {
            best_d2 = d2;
            best = i;
        }
    }

    if(best >= 0)
    {
        u->target_kind = GameTarget_Building;
        u->target_index = (U16)best;
        u->path_len = 0;
        u->path_index = 0;
        u->repath_timer = 0.0f;
        return;
    }

    u->target_kind = GameTarget_None;
    u->target_index = 0;
}

function B8
Game_RepathToTarget(GameUnit *u)
{
    S32 start = Game_NearestPassableCell((S32)Floor(u->x), (S32)Floor(u->y), 3);
    if(start < 0)
    {
        return false;
    }

    S32 goal = -1;

    if(u->target_kind == GameTarget_Unit)
    {
        GameUnit *t = &g_game.units[u->target_index];
        goal = Game_NearestPassableCell((S32)Floor(t->x), (S32)Floor(t->y), 3);
    }
    else if(u->target_kind == GameTarget_Building)
    {
        GameBuilding *b = &g_game.buildings[u->target_index];
        GameBuildingDef *def = &game_building_defs[b->kind];
        goal = Game_FindGoalNearRect(b->x, b->y, def->w, def->h, u->x, u->y);
    }

    if(goal < 0)
    {
        return false;
    }

    U16 len = 0;
    B8 ok = Game_Pathfind(start % GAME_GRID_W, start / GAME_GRID_W,
                          goal % GAME_GRID_W, goal / GAME_GRID_W,
                          u->path, &len, GAME_MAX_PATH);

    if(ok && len > 0)
    {
        u->path_len = len;
        u->path_index = 0;
        u->state = GameUnit_Move;
        return true;
    }

    return false;
}

function void
Game_UnitFollowPath(GameUnit *u, F32 dt)
{
    if(u->path_index >= u->path_len)
    {
        u->state = GameUnit_Idle;
        u->path_len = 0;
        u->path_index = 0;
        return;
    }

    F32 step = u->speed * dt;
    S32 guard = 0;

    while(step > 0.0001f && u->path_index < u->path_len && guard < 64)
    {
        guard += 1;

        U16 node = u->path[u->path_index];
        F32 tx = (F32)(node % GAME_GRID_W) + 0.5f;
        F32 ty = (F32)(node / GAME_GRID_W) + 0.5f;
        F32 dx = tx - u->x;
        F32 dy = ty - u->y;
        F32 d = sqrtf(dx * dx + dy * dy);

        if(d < 0.0001f)
        {
            u->path_index += 1;
            continue;
        }

        u->facing = atan2f(dy, dx);

        if(d <= step)
        {
            u->x = tx;
            u->y = ty;
            step -= d;
            u->path_index += 1;
        }
        else
        {
            u->x += (dx / d) * step;
            u->y += (dy / d) * step;
            step = 0.0f;
        }
    }

    if(u->path_index >= u->path_len)
    {
        u->state = GameUnit_Idle;
        u->path_len = 0;
        u->path_index = 0;
    }
}

//
// WORKERS / DIGGING
//

function B8
Game_CellHasAdjacentPassable(S32 cx, S32 cy)
{
    static const S32 ndx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static const S32 ndy[8] = {0, 0, 1, -1, 1, -1, 1, -1};

    for(S32 k = 0; k < 8; k += 1)
    {
        if(Game_CellPassable(cx + ndx[k], cy + ndy[k]))
        {
            return true;
        }
    }

    return false;
}

function S32
Game_FindAdjacentPassable(S32 cx, S32 cy, F32 ux, F32 uy)
{
    static const S32 ndx[8] = {1, -1, 0, 0, 1, 1, -1, -1};
    static const S32 ndy[8] = {0, 0, 1, -1, 1, -1, 1, -1};

    S32 best = -1;
    F32 best_d2 = 1e30f;

    for(S32 k = 0; k < 8; k += 1)
    {
        S32 tx = cx + ndx[k];
        S32 ty = cy + ndy[k];

        if(!Game_CellPassable(tx, ty))
        {
            continue;
        }

        F32 dx = (F32)tx + 0.5f - ux;
        F32 dy = (F32)ty + 0.5f - uy;
        F32 d2 = dx * dx + dy * dy;

        if(d2 < best_d2)
        {
            best_d2 = d2;
            best = Game_Idx(tx, ty);
        }
    }

    return best;
}

function void
Game_ClearDigBlockedFlags(void)
{
    for(S32 i = 0; i < GAME_GRID_CELLS; i += 1)
    {
        g_game.cells[i].flags &= (U8)~GAME_CELL_FLAG_DIG_BLOCKED;
    }
}

function void
Game_DigJobsCompact(void)
{
    U32 write = 0;

    for(U32 i = 0; i < g_game.dig_job_count; i += 1)
    {
        S32 index = g_game.dig_jobs[i];
        if(index < 0 || index >= GAME_GRID_CELLS)
        {
            continue;
        }

        GameCell *c = &g_game.cells[index];
        if((c->kind == GameCell_Dirt || c->kind == GameCell_Gold) &&
           (c->flags & GAME_CELL_FLAG_DIG))
        {
            g_game.dig_jobs[write] = index;
            write += 1;
        }
    }

    g_game.dig_job_count = write;
}

function void
Game_WorkCellComplete(S32 index)
{
    if(index < 0 || index >= GAME_GRID_CELLS)
    {
        return;
    }

    GameCell *c = &g_game.cells[index];
    if(c->kind != GameCell_Dirt && c->kind != GameCell_Gold)
    {
        return;
    }

    c->kind = GameCell_Floor;
    c->owner = GAME_PLAYER_HUMAN;
    c->flags = 0;
    c->gold = 0.0f;
    c->pad2 = 0;

    static const S32 ndx[4] = {1, -1, 0, 0};
    static const S32 ndy[4] = {0, 0, 1, -1};

    for(S32 k = 0; k < 4; k += 1)
    {
        S32 nx = index % GAME_GRID_W + ndx[k];
        S32 ny = index / GAME_GRID_W + ndy[k];
        GameCell *n = Game_CellAt(nx, ny);

        if(!n)
        {
            continue;
        }

        if(n->kind == GameCell_Floor || n->kind == GameCell_Gold)
        {
            if(n->owner == GAME_PLAYER_NONE || n->owner == GAME_PLAYER_HUMAN)
            {
                n->owner = GAME_PLAYER_HUMAN;
            }
        }
    }

    g_game.flow.dirty = true;
    Game_ClearDigBlockedFlags();
}

function void
Game_WorkerFinishJob(GameUnit *u)
{
    Game_UnitCancelDig(u);
    u->state = GameUnit_Idle;
    u->dig_scan_timer = 0.0f;
}

function B8
Game_WorkerAssignJob(GameUnit *u, S32 cell)
{
    if(cell < 0 || cell >= GAME_GRID_CELLS)
    {
        return false;
    }

    GameCell *c = &g_game.cells[cell];
    B8 workable = (c->kind == GameCell_Dirt || c->kind == GameCell_Gold);

    if(!workable ||
       !(c->flags & GAME_CELL_FLAG_DIG) ||
       (c->flags & (GAME_CELL_FLAG_DIG_RESERVED | GAME_CELL_FLAG_DIG_BLOCKED)) ||
       (c->kind == GameCell_Gold && c->owner == GAME_PLAYER_ENEMY))
    {
        return false;
    }

    S32 cx = cell % GAME_GRID_W;
    S32 cy = cell / GAME_GRID_W;
    S32 goal = Game_FindAdjacentPassable(cx, cy, u->x, u->y);
    S32 start = Game_NearestPassableCell((S32)Floor(u->x), (S32)Floor(u->y), 2);

    if(goal < 0 || start < 0)
    {
        return false;
    }

    U16 len = 0;
    B8 ok = Game_Pathfind(start % GAME_GRID_W, start / GAME_GRID_W,
                          goal % GAME_GRID_W, goal / GAME_GRID_W,
                          u->path, &len, GAME_MAX_PATH);

    if(!ok)
    {
        c->flags |= GAME_CELL_FLAG_DIG_BLOCKED;
        return false;
    }

    c->flags |= GAME_CELL_FLAG_DIG_RESERVED;
    u->dig_target = cell;
    u->dig_timer = 0.0f;
    u->path_len = len;
    u->path_index = 0;
    u->repath_timer = 1.1f;
    u->state = (len > 0) ? GameUnit_Move : GameUnit_Dig;
    u->target_kind = GameTarget_None;

    return true;
}

function void
Game_WorkerFindJob(GameUnit *u, S32 unit_index)
{
    u->dig_scan_timer = 0.4f + (F32)(unit_index % 5) * 0.06f;
    u->dig_timer = 0.0f;

    S32 best = -1;
    F32 best_d2 = 1e30f;

    for(U32 i = 0; i < g_game.dig_job_count; i += 1)
    {
        S32 index = g_game.dig_jobs[i];

        if(index < 0 || index >= GAME_GRID_CELLS)
        {
            continue;
        }

        GameCell *c = &g_game.cells[index];
        B8 workable = (c->kind == GameCell_Dirt || c->kind == GameCell_Gold);

        if(!workable ||
           !(c->flags & GAME_CELL_FLAG_DIG) ||
           (c->flags & (GAME_CELL_FLAG_DIG_RESERVED | GAME_CELL_FLAG_DIG_BLOCKED)) ||
           (c->kind == GameCell_Gold && c->owner == GAME_PLAYER_ENEMY))
        {
            continue;
        }

        S32 cx = index % GAME_GRID_W;
        S32 cy = index / GAME_GRID_W;

        if(!Game_CellHasAdjacentPassable(cx, cy))
        {
            continue;
        }

        F32 dx = (F32)cx + 0.5f - u->x;
        F32 dy = (F32)cy + 0.5f - u->y;
        F32 d2 = dx * dx + dy * dy;

        if(d2 < best_d2)
        {
            best_d2 = d2;
            best = index;
        }
    }

    if(best >= 0)
    {
        Game_WorkerAssignJob(u, best);
    }
}

function void
Game_WorkerThink(GameUnit *u, S32 index, F32 dt)
{
    u->flash = Max(0.0f, u->flash - dt);
    u->dig_scan_timer = Max(0.0f, u->dig_scan_timer - dt);
    u->repath_timer -= dt;

    if(u->dig_target >= 0)
    {
        if(u->dig_target >= GAME_GRID_CELLS)
        {
            Game_WorkerFinishJob(u);
            return;
        }

        GameCell *c = &g_game.cells[u->dig_target];
        B8 workable = (c->kind == GameCell_Dirt || c->kind == GameCell_Gold);

        if(!workable ||
           !(c->flags & GAME_CELL_FLAG_DIG) ||
           (c->kind == GameCell_Gold && c->owner == GAME_PLAYER_ENEMY))
        {
            Game_WorkerFinishJob(u);
            return;
        }

        S32 cx = u->dig_target % GAME_GRID_W;
        S32 cy = u->dig_target / GAME_GRID_W;
        S32 ux = (S32)Floor(u->x);
        S32 uy = (S32)Floor(u->y);
        F32 dx = (F32)cx + 0.5f - u->x;
        F32 dy = (F32)cy + 0.5f - u->y;

        B8 adjacent = abs(ux - cx) <= 1 && abs(uy - cy) <= 1;

        if(adjacent)
        {
            u->facing = atan2f(dy, dx);

            if(c->kind == GameCell_Gold)
            {
                u->state = GameUnit_Mine;

                if(c->owner == GAME_PLAYER_NONE)
                {
                    c->owner = GAME_PLAYER_HUMAN;
                }

                GamePlayer *p = &g_game.players[GAME_PLAYER_HUMAN];
                F32 cap = Game_GoldCap(GAME_PLAYER_HUMAN);

                if(p->gold < cap && c->gold > 0.0f)
                {
                    F32 take = Min(c->gold, GAME_MINE_RATE * dt);
                    take = Min(take, cap - p->gold);

                    if(take > 0.0f)
                    {
                        c->gold -= take;
                        p->gold += take;
                    }

                    if(c->gold <= 0.01f)
                    {
                        c->gold = 0.0f;
                        Game_WorkCellComplete(u->dig_target);
                        Game_UnitCancelDig(u);
                        u->state = GameUnit_Idle;
                        u->dig_scan_timer = 0.0f;
                        u->path_len = 0;
                        u->path_index = 0;
                    }
                }

                return;
            }

            u->state = GameUnit_Dig;
            u->dig_timer += dt;

            if(u->dig_timer >= GAME_DIG_SECONDS)
            {
                S32 done = u->dig_target;
                Game_WorkCellComplete(done);
                Game_UnitCancelDig(u);
                u->state = GameUnit_Idle;
                u->dig_scan_timer = 0.0f;
                u->path_len = 0;
                u->path_index = 0;
            }
            return;
        }

        u->state = GameUnit_Move;

        if(u->repath_timer <= 0.0f || u->path_len == 0)
        {
            S32 goal = Game_FindAdjacentPassable(cx, cy, u->x, u->y);
            S32 start = Game_NearestPassableCell((S32)Floor(u->x), (S32)Floor(u->y), 2);

            if(goal < 0 || start < 0)
            {
                c->flags |= GAME_CELL_FLAG_DIG_BLOCKED;
                Game_WorkerFinishJob(u);
                return;
            }

            U16 len = 0;
            B8 ok = Game_Pathfind(start % GAME_GRID_W, start / GAME_GRID_W,
                                  goal % GAME_GRID_W, goal / GAME_GRID_W,
                                  u->path, &len, GAME_MAX_PATH);

            if(ok)
            {
                u->path_len = len;
                u->path_index = 0;
                u->repath_timer = 1.1f;
            }
            else
            {
                c->flags |= GAME_CELL_FLAG_DIG_BLOCKED;
                Game_WorkerFinishJob(u);
                return;
            }
        }

        if(u->path_len > 0)
        {
            Game_UnitFollowPath(u, dt);
        }
        return;
    }

    if(u->state == GameUnit_Move)
    {
        Game_UnitFollowPath(u, dt);
        return;
    }

    u->state = GameUnit_Idle;

    if(u->dig_scan_timer <= 0.0f)
    {
        Game_WorkerFindJob(u, index);
    }
}

function void
Game_DealDamage(GameUnit *u)
{
    F32 damage = u->damage * Game_DamageMultiplier(u->owner);

    if(u->target_kind == GameTarget_Unit)
    {
        GameUnit *t = &g_game.units[u->target_index];
        if(!t->used)
        {
            return;
        }

        t->hp -= damage;
        t->flash = 0.10f;

        if(t->hp <= 0.0f)
        {
            Game_KillUnit(u->target_index, u->owner);
        }
    }
    else if(u->target_kind == GameTarget_Building)
    {
        GameBuilding *b = &g_game.buildings[u->target_index];
        if(!b->used)
        {
            return;
        }

        b->hp -= damage;
        b->flash = 0.12f;

        if(b->hp <= 0.0f)
        {
            Game_DestroyBuilding(u->target_index);
        }
    }
}

function void
Game_UnitThink(S32 index, F32 dt)
{
    GameUnit *u = &g_game.units[index];

    if(u->kind == GameUnitKind_Worker)
    {
        Game_WorkerThink(u, index, dt);
        return;
    }

    if(!Game_TargetValid(u) && u->target_kind != GameTarget_None)
    {
        u->target_kind = GameTarget_None;
        u->target_index = 0;
        u->path_len = 0;
        u->path_index = 0;
        u->state = GameUnit_Idle;
    }

    u->flash = Max(0.0f, u->flash - dt);
    u->attack_timer = Max(0.0f, u->attack_timer - dt);
    u->repath_timer -= dt;
    u->retarget_timer -= dt;

    B8 can_acquire = (u->state == GameUnit_Idle) || (u->owner == GAME_PLAYER_ENEMY);

    if(u->target_kind == GameTarget_None && can_acquire && u->retarget_timer <= 0.0f)
    {
        Game_AcquireTarget(u);
        u->retarget_timer = 0.35f + (F32)(index % 7) * 0.05f;
    }

    if(u->target_kind != GameTarget_None)
    {
        F32 dist = Game_DistanceToTarget(u);

        if(dist <= u->range)
        {
            u->state = GameUnit_Attack;
            u->path_len = 0;
            u->path_index = 0;

            F32 tx = 0.0f;
            F32 ty = 0.0f;
            Game_TargetCenter(u, &tx, &ty);
            u->facing = atan2f(ty - u->y, tx - u->x);

            if(u->attack_timer <= 0.0f)
            {
                Game_DealDamage(u);
                u->attack_timer = u->attack_rate;
                u->flash = 0.12f;
            }
            return;
        }

        // Long-range enemy navigation uses the shared flow field when the
        // target is the player portal. A* remains for short chases and orders.
        if(u->owner == GAME_PLAYER_ENEMY && u->target_kind == GameTarget_Building)
        {
            GameBuilding *tb = &g_game.buildings[u->target_index];
            if(tb->kind == GameBuilding_Portal && g_game.flow.valid)
            {
                u->state = GameUnit_Move;
                if(Game_UnitFollowFlow(u, dt))
                {
                    return;
                }
            }
        }

        if(u->repath_timer <= 0.0f ||
           (u->state == GameUnit_Move && u->path_len == 0))
        {
            if(Game_RepathToTarget(u))
            {
                u->repath_timer = 1.1f;
            }
            else
            {
                u->repath_timer = 0.8f;
                u->state = GameUnit_Idle;
            }
        }

        if(u->path_len > 0)
        {
            u->state = GameUnit_Move;
            Game_UnitFollowPath(u, dt);
        }
        return;
    }

    if(u->state == GameUnit_Move)
    {
        Game_UnitFollowPath(u, dt);
    }
    else
    {
        u->state = GameUnit_Idle;
    }
}

//
// ECONOMY / WAVES / RESULT
//

function void
Game_EconomyTick(F32 dt)
{
    U32 treasuries[3] = {};
    U32 hatcheries[3] = {};
    U32 libraries[3] = {};
    U32 camps[3] = {};

    for(S32 i = 0; i < GAME_MAX_BUILDINGS; i += 1)
    {
        GameBuilding *b = &g_game.buildings[i];
        if(!b->used || b->owner > 2)
        {
            continue;
        }

        switch(b->kind)
        {
            case GameBuilding_Treasury: treasuries[b->owner] += 1; break;
            case GameBuilding_Hatchery: hatcheries[b->owner] += 1; break;
            case GameBuilding_Library:  libraries[b->owner] += 1; break;
            case GameBuilding_Camp:     camps[b->owner] += 1; break;
            default: break;
        }
    }

    for(U8 owner = GAME_PLAYER_HUMAN; owner <= GAME_PLAYER_ENEMY; owner += 1)
    {
        GamePlayer *p = &g_game.players[owner];
        if(!p->alive)
        {
            continue;
        }

        p->research += (F32)libraries[owner] * 1.0f * dt;

        F32 food_cap = 50.0f + 25.0f * (F32)hatcheries[owner];
        F32 food_rate = 0.10f + 0.50f * (F32)hatcheries[owner];
        p->food = Min(food_cap, p->food + food_rate * dt);

        // hatcheries heal nearby friendly units while there is food
        if(p->food > 0.5f)
        {
            for(S32 i = 0; i < GAME_MAX_BUILDINGS; i += 1)
            {
                GameBuilding *b = &g_game.buildings[i];
                if(!b->used || b->owner != owner || b->kind != GameBuilding_Hatchery)
                {
                    continue;
                }

                GameBuildingDef *def = &game_building_defs[b->kind];
                F32 hx = (F32)b->x + (F32)def->w * 0.5f;
                F32 hy = (F32)b->y + (F32)def->h * 0.5f;

                for(S32 ui = 0; ui < GAME_MAX_UNITS; ui += 1)
                {
                    GameUnit *u = &g_game.units[ui];
                    if(!u->used || u->owner != owner || u->hp >= u->max_hp)
                    {
                        continue;
                    }

                    F32 dx = u->x - hx;
                    F32 dy = u->y - hy;
                    if(dx * dx + dy * dy <= 9.0f)
                    {
                        u->hp = Min(u->max_hp, u->hp + 2.0f * dt);
                    }
                }
            }
        }

        p->gold = Min(p->gold, 500.0f + 1000.0f * (F32)treasuries[owner]);
        p->food = Min(p->food, food_cap);
    }

    // passive gold from claimed veins
    for(S32 i = 0; i < GAME_GRID_CELLS; i += 1)
    {
        GameCell *c = &g_game.cells[i];
        if(c->kind != GameCell_Gold || c->owner == GAME_PLAYER_NONE || c->gold <= 0.0f)
        {
            continue;
        }

        U8 owner = c->owner;
        if(owner > 2)
        {
            continue;
        }

        F32 cap = 500.0f + 1000.0f * (F32)treasuries[owner];
        GamePlayer *p = &g_game.players[owner];
        if(!p->alive || p->gold >= cap)
        {
            continue;
        }

        F32 amount = Min(c->gold, 0.35f * dt);
        c->gold -= amount;
        p->gold = Min(cap, p->gold + amount);

        if(c->gold <= 0.01f)
        {
            c->gold = 0.0f;
            c->kind = GameCell_Floor; // depleted veins become walkable floor
            g_game.flow.dirty = true;
        }
    }
}

function void
Game_WavesTick(F32 dt)
{
    g_game.wave_timer -= dt;

    if(g_game.wave_timer > 0.0f)
    {
        return;
    }

    S32 portal = Game_FindPortal(GAME_PLAYER_ENEMY);
    if(portal < 0)
    {
        g_game.wave_timer = 999.0f;
        return;
    }

    g_game.wave_number += 1;

    S32 count = MinS32(2 + (S32)(g_game.wave_number / 2), 8);
    GameBuilding *b = &g_game.buildings[portal];
    GameBuildingDef *def = &game_building_defs[b->kind];
    S32 cx = (S32)b->x + def->w / 2;
    S32 cy = (S32)b->y + def->h / 2;

    F32 hp = 60.0f + (F32)g_game.wave_number * 6.0f;
    F32 damage = 7.0f + (F32)g_game.wave_number * 0.6f;

    S32 spawned = 0;
    for(S32 i = 0; i < count; i += 1)
    {
        if(Game_SpawnUnit(GAME_PLAYER_ENEMY, GameUnitKind_Melee, cx, cy, hp, damage, 1.6f) >= 0)
        {
            spawned += 1;
        }
    }

    g_game.wave_timer = Max(18.0f, 40.0f - (F32)g_game.wave_number * 1.5f);

    Game_Message("Oleada %u: %d enemigos", g_game.wave_number, spawned);
}

function void
Game_CheckResult(void)
{
    if(g_game.result != GameResult_None)
    {
        return;
    }

    if(Game_CountBuilding(GAME_PLAYER_HUMAN, GameBuilding_Portal) == 0)
    {
        g_game.result = GameResult_Lose;
        Game_Message("Tu portal ha caido. F5 para reiniciar.");
        return;
    }

    if(Game_CountBuilding(GAME_PLAYER_ENEMY, GameBuilding_Portal) == 0)
    {
        g_game.result = GameResult_Win;
        Game_Message("Victoria: has destruido el portal enemigo!");
    }
}

function void
Game_Tick(F32 dt)
{
    if(g_game.result != GameResult_None)
    {
        return;
    }

    Game_EconomyTick(dt);
    Game_FlowFieldTick(dt);

    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        if(g_game.units[i].used)
        {
            Game_UnitThink(i, dt);
        }
    }

    Game_WavesTick(dt);
    Game_CheckResult();
}

function void
Game_Advance(F32 dt)
{
    g_game.message_t = Max(0.0f, g_game.message_t - dt);
    g_game.order_t = Max(0.0f, g_game.order_t - dt);

    if(g_game.paused || g_game.result != GameResult_None)
    {
        return;
    }

    g_game.accum += dt * (F32)g_game.time_scale;

    S32 steps = 0;
    while(g_game.accum >= GAME_TICK_DT && steps < 20)
    {
        Game_Tick(GAME_TICK_DT);
        g_game.accum -= GAME_TICK_DT;
        steps += 1;
    }

    if(steps == 20)
    {
        g_game.accum = 0.0f; // drop the backlog after a hitch
    }
}

//
// INIT / RESET
//

function void
Game_ClampCamera(void)
{
    g_game.cam.zoom = Clamp(GAME_ZOOM_MIN, g_game.cam.zoom, GAME_ZOOM_MAX);

    F32 cell_px = GAME_TILE_PX * g_game.cam.zoom;
    F32 half_w = (F32)INTERNAL_WIDTH * 0.5f / cell_px;
    F32 half_h = (F32)INTERNAL_HEIGHT * 0.5f / cell_px;

    if(half_w * 2.0f >= (F32)GAME_GRID_W)
    {
        g_game.cam.x = (F32)GAME_GRID_W * 0.5f;
    }
    else
    {
        g_game.cam.x = Clamp(half_w, g_game.cam.x, (F32)GAME_GRID_W - half_w);
    }

    if(half_h * 2.0f >= (F32)GAME_GRID_H)
    {
        g_game.cam.y = (F32)GAME_GRID_H * 0.5f;
    }
    else
    {
        g_game.cam.y = Clamp(half_h, g_game.cam.y, (F32)GAME_GRID_H - half_h);
    }
}

function void
Game_PruneSelection(void)
{
    U32 write = 0;

    for(U32 i = 0; i < g_game.selected_count; i += 1)
    {
        U16 index = g_game.selected_units[i];
        if(index < GAME_MAX_UNITS)
        {
            GameUnit *u = &g_game.units[index];
            if(u->used && u->owner == GAME_PLAYER_HUMAN)
            {
                g_game.selected_units[write] = index;
                write += 1;
            }
        }
    }

    g_game.selected_count = write;

    if(g_game.selected_building != 0)
    {
        S32 index = (S32)g_game.selected_building - 1;
        if(index < 0 || index >= GAME_MAX_BUILDINGS || !g_game.buildings[index].used)
        {
            g_game.selected_building = 0;
        }
    }
}

function void
Game_Reset(U32 seed)
{
    g_game.seed = seed;
    g_game.paused = false;
    g_game.debug_paths = false;
    g_game.minimap = true;
    g_game.result = GameResult_None;
    g_game.accum = 0.0f;
    g_game.wave_timer = 35.0f;
    g_game.wave_number = 0;
    g_game.time_scale = 1;
    g_game.message_t = 0.0f;
    g_game.message[0] = '\0';
    g_game.order_t = 0.0f;
    g_game.build_kind = -1;
    g_game.dig_mode = false;
    g_game.drag_active = false;
    g_game.dig_drag_active = false;
    g_game.dig_erase = false;
    g_game.dig_job_count = 0;
    g_game.selected_count = 0;
    g_game.selected_building = 0;

    Platform_MemZero(g_game.cells, sizeof(GameCell) * GAME_GRID_CELLS);
    Platform_MemZero(g_game.buildings, sizeof(g_game.buildings));
    Platform_MemZero(g_game.units, sizeof(g_game.units));
    Platform_MemZero(g_game.players, sizeof(g_game.players));

    GamePlayer *human = &g_game.players[GAME_PLAYER_HUMAN];
    human->alive = true;
    human->gold = 400.0f;
    human->food = 40.0f;
    human->research = 0.0f;

    GamePlayer *enemy = &g_game.players[GAME_PLAYER_ENEMY];
    enemy->alive = true;
    enemy->gold = 0.0f;
    enemy->food = 0.0f;
    enemy->research = 0.0f;

    Game_GenerateMap(seed);

    S32 player_portal = Game_AddBuilding(GAME_PLAYER_HUMAN, GameBuilding_Portal,
                                         g_game.player_start_x, g_game.player_start_y);
    S32 enemy_portal = Game_AddBuilding(GAME_PLAYER_ENEMY, GameBuilding_Portal,
                                        g_game.enemy_start_x, g_game.enemy_start_y);

    if(player_portal < 0 || enemy_portal < 0)
    {
        Game_Message("Error generando el mapa");
        return;
    }

    Game_ClaimRect(GAME_PLAYER_HUMAN, g_game.player_start_x, g_game.player_start_y, 3, 3, 13);
    Game_ClaimRect(GAME_PLAYER_ENEMY, g_game.enemy_start_x, g_game.enemy_start_y, 3, 3, 13);

    S32 ppx = g_game.player_start_x + 1;
    S32 ppy = g_game.player_start_y + 1;
    Game_SpawnUnit(GAME_PLAYER_HUMAN, GameUnitKind_Melee, ppx, ppy, 80.0f, 9.0f, 2.0f);
    Game_SpawnUnit(GAME_PLAYER_HUMAN, GameUnitKind_Melee, ppx, ppy, 80.0f, 9.0f, 2.0f);
    Game_SpawnUnit(GAME_PLAYER_HUMAN, GameUnitKind_Worker, ppx, ppy, 45.0f, 0.0f, 2.6f);

    g_game.cam.x = (F32)g_game.player_start_x + 1.5f;
    g_game.cam.y = (F32)g_game.player_start_y + 1.5f;
    g_game.cam.zoom = 1.0f;
    Game_ClampCamera();

    g_game.flow.dirty = true;
    g_game.flow.timer = 0.0f;
    Game_FlowFieldTick(0.0f);

    Game_Message("Construye, excava y defiende tu portal");
}

function B8
Game_Init(void)
{
    if(g_game.inited)
    {
        return true;
    }

    Arena *arena = &g_app.persist;

    g_game.cells = PushArrayZero(arena, GameCell, GAME_GRID_CELLS);

    g_game.astar.closed = PushArrayZero(arena, U8, GAME_GRID_CELLS);
    g_game.astar.parent = PushArrayZero(arena, S32, GAME_GRID_CELLS);
    g_game.astar.g = PushArrayZero(arena, F32, GAME_GRID_CELLS);
    g_game.astar.path_tmp = PushArrayZero(arena, S32, GAME_GRID_CELLS);
    g_game.astar.heap_cap = GAME_GRID_CELLS * 4;
    g_game.astar.heap = PushArrayZero(arena, GameHeapEntry, g_game.astar.heap_cap);
    g_game.astar.heap_count = 0;

    g_game.flow.dist = PushArrayZero(arena, U32, GAME_GRID_CELLS);
    g_game.flow.queue = PushArrayZero(arena, U32, GAME_GRID_CELLS);
    g_game.flow.valid = false;
    g_game.flow.dirty = true;
    g_game.flow.timer = 0.0f;

    g_game.dig_jobs = PushArrayZero(arena, S32, GAME_GRID_CELLS);
    g_game.dig_job_count = 0;

    if(!g_game.cells || !g_game.astar.closed || !g_game.astar.parent ||
       !g_game.astar.g || !g_game.astar.path_tmp || !g_game.astar.heap ||
       !g_game.flow.dist || !g_game.flow.queue || !g_game.dig_jobs)
    {
        return false;
    }

    Game_Reset(12345u);
    g_game.inited = true;

    printf("[startup] game: %dx%d grid, %u units, %u buildings\n",
           GAME_GRID_W, GAME_GRID_H, GAME_MAX_UNITS, GAME_MAX_BUILDINGS);

    return true;
}

//
// INPUT
//

function Vec2F32
Game_ScreenToWorld(Vec2F32 screen)
{
    F32 cell_px = GAME_TILE_PX * g_game.cam.zoom;
    return V2(g_game.cam.x + (screen.x - (F32)INTERNAL_WIDTH * 0.5f) / cell_px,
              g_game.cam.y + (screen.y - (F32)INTERNAL_HEIGHT * 0.5f) / cell_px);
}

function Vec2F32
Game_WorldToScreen(Vec2F32 world)
{
    F32 cell_px = GAME_TILE_PX * g_game.cam.zoom;
    return V2((world.x - g_game.cam.x) * cell_px + (F32)INTERNAL_WIDTH * 0.5f,
              (world.y - g_game.cam.y) * cell_px + (F32)INTERNAL_HEIGHT * 0.5f);
}

function B8
Game_MouseOverHUD(void)
{
    // the HUD rectangle is a fallback for the first frame; after that the UI
    // pointer chain decides, so transparent/passthrough areas can let clicks
    // reach the world.
    return g_ui.input.mouse.x >= GAME_HUD_X || UI_PointerCaptured();
}

function B8
Game_MouseOverMinimap(Vec2F32 mouse)
{
    if(!g_game.minimap)
    {
        return false;
    }

    F32 mm_x = GAME_MINIMAP_MARGIN;
    F32 mm_y = (F32)INTERNAL_HEIGHT - GAME_MINIMAP_MARGIN - GAME_MINIMAP_SIZE;

    return mouse.x >= mm_x && mouse.x < mm_x + GAME_MINIMAP_SIZE &&
           mouse.y >= mm_y && mouse.y < mm_y + GAME_MINIMAP_SIZE;
}

function B8
Game_ScreenToCell(Vec2F32 screen, S32 *out_x, S32 *out_y)
{
    Vec2F32 world = Game_ScreenToWorld(screen);
    S32 x = (S32)Floor(world.x);
    S32 y = (S32)Floor(world.y);

    if(!Game_InBounds(x, y))
    {
        return false;
    }

    *out_x = x;
    *out_y = y;
    return true;
}

function S32
Game_UnitAtWorld(Vec2F32 world)
{
    S32 best = -1;
    F32 best_d2 = 0.45f * 0.45f;

    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        GameUnit *u = &g_game.units[i];
        if(!u->used)
        {
            continue;
        }

        F32 dx = u->x - world.x;
        F32 dy = u->y - world.y;
        F32 d2 = dx * dx + dy * dy;

        if(d2 <= best_d2)
        {
            best_d2 = d2;
            best = i;
        }
    }

    return best;
}

function void
Game_AddSelectedUnit(S32 index, B8 additive)
{
    if(index < 0 || index >= GAME_MAX_UNITS)
    {
        return;
    }

    if(!additive)
    {
        g_game.selected_count = 0;
        g_game.selected_building = 0;
    }

    g_game.selected_building = 0;

    for(U32 i = 0; i < g_game.selected_count; i += 1)
    {
        if(g_game.selected_units[i] == (U16)index)
        {
            return;
        }
    }

    if(g_game.selected_count < GAME_MAX_SELECTED)
    {
        g_game.selected_units[g_game.selected_count] = (U16)index;
        g_game.selected_count += 1;
    }
}

function void
Game_ClearSelection(void)
{
    g_game.selected_count = 0;
    g_game.selected_building = 0;
}

function void
Game_ClickSelect(Vec2F32 mouse, B8 additive)
{
    Vec2F32 world = Game_ScreenToWorld(mouse);
    S32 unit = Game_UnitAtWorld(world);

    if(unit >= 0)
    {
        Game_AddSelectedUnit(unit, additive);
        return;
    }

    S32 cx = 0;
    S32 cy = 0;
    if(Game_ScreenToCell(mouse, &cx, &cy))
    {
        GameCell *c = Game_CellAt(cx, cy);
        if(c && c->building != 0)
        {
            if(!additive)
            {
                g_game.selected_count = 0;
            }
            g_game.selected_building = c->building;
            return;
        }
    }

    if(!additive)
    {
        Game_ClearSelection();
    }
}

function void
Game_BoxSelect(Vec2F32 a, Vec2F32 b, B8 additive)
{
    Rng2F32 rect = Rng2F32Make(a, b);

    g_game.selected_building = 0;

    if(!additive)
    {
        g_game.selected_count = 0;
    }

    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        GameUnit *u = &g_game.units[i];
        if(!u->used || u->owner != GAME_PLAYER_HUMAN)
        {
            continue;
        }

        Vec2F32 screen = Game_WorldToScreen(V2(u->x, u->y));
        if(Rng2F32Contains(rect, screen))
        {
            Game_AddSelectedUnit(i, true);
        }
    }
}

function void
Game_SetMoveOrder(GameUnit *u, S32 goal_cell)
{
    if(u->kind == GameUnitKind_Worker)
    {
        Game_UnitCancelDig(u);
    }

    S32 start = Game_NearestPassableCell((S32)Floor(u->x), (S32)Floor(u->y), 3);
    if(start < 0 || goal_cell < 0)
    {
        return;
    }

    U16 len = 0;
    B8 ok = Game_Pathfind(start % GAME_GRID_W, start / GAME_GRID_W,
                          goal_cell % GAME_GRID_W, goal_cell / GAME_GRID_W,
                          u->path, &len, GAME_MAX_PATH);

    if(ok && len > 0)
    {
        u->target_kind = GameTarget_None;
        u->target_index = 0;
        u->path_len = len;
        u->path_index = 0;
        u->state = GameUnit_Move;
        u->repath_timer = 0.0f;
    }
}

function void
Game_OrderAtMouse(Vec2F32 mouse)
{
    if(g_game.selected_count == 0)
    {
        Game_Message("Sin unidades seleccionadas");
        return;
    }

    Vec2F32 world = Game_ScreenToWorld(mouse);
    S32 hit_unit = Game_UnitAtWorld(world);
    S32 cx = 0;
    S32 cy = 0;
    B8 has_cell = Game_ScreenToCell(mouse, &cx, &cy);
    S32 hit_building = -1;

    if(has_cell)
    {
        GameCell *c = Game_CellAt(cx, cy);
        if(c && c->building != 0)
        {
            hit_building = (S32)c->building - 1;
        }
    }

    B8 attack = false;
    U8 target_kind = GameTarget_None;
    U16 target_index = 0;

    if(hit_unit >= 0 && g_game.units[hit_unit].owner != GAME_PLAYER_HUMAN)
    {
        attack = true;
        target_kind = GameTarget_Unit;
        target_index = (U16)hit_unit;
    }
    else if(hit_unit < 0 && hit_building >= 0 &&
            g_game.buildings[hit_building].owner != GAME_PLAYER_HUMAN)
    {
        attack = true;
        target_kind = GameTarget_Building;
        target_index = (U16)hit_building;
    }

    S32 goal = -1;
    if(!attack)
    {
        if(hit_unit >= 0)
        {
            GameUnit *t = &g_game.units[hit_unit];
            goal = Game_NearestPassableCell((S32)Floor(t->x), (S32)Floor(t->y), 4);
        }
        else if(has_cell)
        {
            goal = Game_NearestPassableCell(cx, cy, 4);
        }
    }

    if(!attack && goal < 0)
    {
        Game_Message("Sin camino hasta ese punto");
        return;
    }

    U32 moved = 0;

    for(U32 i = 0; i < g_game.selected_count; i += 1)
    {
        S32 index = g_game.selected_units[i];
        if(index < 0 || index >= GAME_MAX_UNITS)
        {
            continue;
        }

        GameUnit *u = &g_game.units[index];
        if(!u->used || u->owner != GAME_PLAYER_HUMAN)
        {
            continue;
        }

        if(attack)
        {
            if(u->kind == GameUnitKind_Worker)
            {
                continue;
            }

            u->target_kind = target_kind;
            u->target_index = target_index;
            u->state = GameUnit_Attack;
            u->path_len = 0;
            u->path_index = 0;
            u->repath_timer = 0.0f;
            u->retarget_timer = 0.0f;
        }
        else
        {
            Game_SetMoveOrder(u, goal);
            moved += 1;
        }
    }

    if(attack)
    {
        F32 tx = 0.0f;
        F32 ty = 0.0f;
        if(target_kind == GameTarget_Unit)
        {
            tx = g_game.units[target_index].x;
            ty = g_game.units[target_index].y;
        }
        else
        {
            GameBuilding *b = &g_game.buildings[target_index];
            GameBuildingDef *def = &game_building_defs[b->kind];
            tx = (F32)b->x + (F32)def->w * 0.5f;
            ty = (F32)b->y + (F32)def->h * 0.5f;
        }

        g_game.order_x = tx;
        g_game.order_y = ty;
        g_game.order_t = 0.55f;
    }
    else if(moved > 0)
    {
        g_game.order_x = (F32)(goal % GAME_GRID_W) + 0.5f;
        g_game.order_y = (F32)(goal / GAME_GRID_W) + 0.5f;
        g_game.order_t = 0.55f;
    }
}

function void
Game_ApplyDigRect(Vec2F32 a, Vec2F32 b, B8 erase)
{
    Vec2F32 wa = Game_ScreenToWorld(a);
    Vec2F32 wb = Game_ScreenToWorld(b);

    S32 x0 = MaxS32(0, MinS32((S32)Floor(wa.x), (S32)Floor(wb.x)));
    S32 y0 = MaxS32(0, MinS32((S32)Floor(wa.y), (S32)Floor(wb.y)));
    S32 x1 = MinS32(GAME_GRID_W - 1, MaxS32((S32)Floor(wa.x), (S32)Floor(wb.x)));
    S32 y1 = MinS32(GAME_GRID_H - 1, MaxS32((S32)Floor(wa.y), (S32)Floor(wb.y)));

    U32 changed = 0;

    for(S32 y = y0; y <= y1; y += 1)
    {
        for(S32 x = x0; x <= x1; x += 1)
        {
            S32 index = Game_Idx(x, y);
            GameCell *c = &g_game.cells[index];

            B8 workable = (c->kind == GameCell_Dirt || c->kind == GameCell_Gold);
            if(!workable)
            {
                continue;
            }

            if(!erase && c->kind == GameCell_Gold && c->owner == GAME_PLAYER_ENEMY)
            {
                continue;
            }

            if(erase)
            {
                if(c->flags & GAME_CELL_FLAG_DIG)
                {
                    c->flags &= (U8)~(GAME_CELL_FLAG_DIG |
                                      GAME_CELL_FLAG_DIG_RESERVED |
                                      GAME_CELL_FLAG_DIG_BLOCKED);
                    changed += 1;
                }
            }
            else
            {
                if(!(c->flags & GAME_CELL_FLAG_DIG))
                {
                    c->flags |= GAME_CELL_FLAG_DIG;

                    if(g_game.dig_job_count >= (U32)GAME_GRID_CELLS)
                    {
                        Game_DigJobsCompact();
                    }

                    if(g_game.dig_job_count < (U32)GAME_GRID_CELLS)
                    {
                        g_game.dig_jobs[g_game.dig_job_count] = index;
                        g_game.dig_job_count += 1;
                    }

                    changed += 1;
                }
            }
        }
    }

    if(erase)
    {
        for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
        {
            GameUnit *u = &g_game.units[i];
            if(!u->used || u->kind != GameUnitKind_Worker || u->dig_target < 0)
            {
                continue;
            }

            if(!(g_game.cells[u->dig_target].flags & GAME_CELL_FLAG_DIG))
            {
                Game_UnitCancelDig(u);
                u->state = GameUnit_Idle;
            }
        }

        Game_DigJobsCompact();
    }
    else
    {
        Game_ClearDigBlockedFlags();
    }

    if(changed == 0)
    {
        Game_Message(erase ? "Nada que cancelar" : "Nada que marcar");
    }
    else
    {
        Game_Message(erase ? "Trabajo cancelado (%u)" : "Trabajo marcado (%u)", changed);
    }
}

function void
Game_HandleInput(void)
{
    if(g_app.input.pressed[VK_F5])
    {
        Game_Reset(g_game.seed + 1u);
        return;
    }

    if(g_game.result != GameResult_None)
    {
        return;
    }

    if(g_ui.input.focus_lost)
    {
        g_game.drag_active = false;
        g_game.dig_drag_active = false;
    }

    if(g_app.input.pressed[VK_SPACE])
    {
        g_game.paused = !g_game.paused;
        Game_Message(g_game.paused ? "Pausa" : "Continuar");
    }

    if(!g_game.paused)
    {
        for(U8 kind = 0; kind < GameBuilding_KindCount; kind += 1)
        {
            if(g_app.input.pressed['1' + kind])
            {
                g_game.build_kind = (g_game.build_kind == (S32)kind) ? -1 : (S32)kind;
                g_game.dig_mode = false;
            }
        }

        if(g_app.input.pressed['R'])
        {
            Game_Recruit(GAME_PLAYER_HUMAN, GameUnitKind_Melee);
        }

        if(g_app.input.pressed['T'])
        {
            Game_Recruit(GAME_PLAYER_HUMAN, GameUnitKind_Worker);
        }
    }

    if(g_app.input.pressed['G'])
    {
        g_game.dig_mode = !g_game.dig_mode;
        if(g_game.dig_mode)
        {
            g_game.build_kind = -1;
        }
    }

    if(g_app.input.pressed[VK_ESCAPE])
    {
        g_game.drag_active = false;
        g_game.dig_drag_active = false;

        if(g_game.build_kind >= 0)
        {
            g_game.build_kind = -1;
        }
        else if(g_game.dig_mode)
        {
            g_game.dig_mode = false;
        }
        else
        {
            Game_ClearSelection();
        }
    }

    if(g_app.input.pressed[VK_F1])
    {
        g_game.debug_paths = !g_game.debug_paths;
    }

    if(g_app.input.pressed['M'])
    {
        g_game.minimap = !g_game.minimap;
    }

    if(g_app.input.pressed['V'])
    {
        g_game.time_scale = (g_game.time_scale == 1) ? 2 : (g_game.time_scale == 2) ? 4 : 1;
        Game_Message("Velocidad %ux", g_game.time_scale);
    }

    // keyboard camera pan
    F32 cell_px = GAME_TILE_PX * g_game.cam.zoom;
    F32 pan = 900.0f * g_ui.dt / cell_px;

    if(g_app.input.down['W'] || g_app.input.down[VK_UP])    g_game.cam.y -= pan;
    if(g_app.input.down['S'] || g_app.input.down[VK_DOWN])  g_game.cam.y += pan;
    if(g_app.input.down['A'] || g_app.input.down[VK_LEFT])  g_game.cam.x -= pan;
    if(g_app.input.down['D'] || g_app.input.down[VK_RIGHT]) g_game.cam.x += pan;

    B8 over_hud = Game_MouseOverHUD();

    // middle mouse drag
    if(g_app.input.mouse_down[2] && !over_hud)
    {
        g_game.cam.x -= g_ui.input.mouse_delta.x / cell_px;
        g_game.cam.y -= g_ui.input.mouse_delta.y / cell_px;
    }

    // wheel zoom at the cursor
    if(g_ui.input.wheel != 0 && !over_hud)
    {
        Vec2F32 before = Game_ScreenToWorld(g_ui.input.mouse);
        g_game.cam.zoom = Clamp(GAME_ZOOM_MIN,
                                g_game.cam.zoom * powf(1.12f, (F32)g_ui.input.wheel),
                                GAME_ZOOM_MAX);
        Vec2F32 after = Game_ScreenToWorld(g_ui.input.mouse);
        g_game.cam.x += before.x - after.x;
        g_game.cam.y += before.y - after.y;
    }

    Game_ClampCamera();

    Vec2F32 mouse = g_ui.input.mouse;

    if(over_hud)
    {
        g_game.drag_active = false;
        g_game.dig_drag_active = false;
        return;
    }

    // minimap: click to jump the camera, and swallow other clicks over it
    if(Game_MouseOverMinimap(mouse))
    {
        F32 mm_x = GAME_MINIMAP_MARGIN;
        F32 mm_y = (F32)INTERNAL_HEIGHT - GAME_MINIMAP_MARGIN - GAME_MINIMAP_SIZE;

        if(g_ui.input.left_pressed)
        {
            F32 tx = (mouse.x - mm_x) / GAME_MINIMAP_SIZE * (F32)GAME_GRID_W;
            F32 ty = (mouse.y - mm_y) / GAME_MINIMAP_SIZE * (F32)GAME_GRID_H;
            g_game.cam.x = tx;
            g_game.cam.y = ty;
            Game_ClampCamera();
        }

        g_game.drag_active = false;
        g_game.dig_drag_active = false;
        return;
    }

    if(g_ui.input.left_pressed)
    {
        if(g_game.build_kind >= 0)
        {
            if(!g_game.paused)
            {
                S32 cx = 0;
                S32 cy = 0;
                if(Game_ScreenToCell(mouse, &cx, &cy))
                {
                    GameBuildingDef *def = &game_building_defs[g_game.build_kind];
                    Game_PlacePlayerBuilding((U8)g_game.build_kind,
                                             cx - (S32)def->w / 2,
                                             cy - (S32)def->h / 2);
                }
            }
        }
        else if(g_game.dig_mode)
        {
            g_game.dig_drag_active = true;
            g_game.dig_erase = (B8)g_ui.input.shift_down;
            g_game.drag_start = mouse;
            g_game.drag_end = mouse;
        }
        else
        {
            g_game.drag_active = true;
            g_game.drag_start = mouse;
            g_game.drag_end = mouse;
        }
    }

    if(g_game.drag_active && g_ui.input.left_down)
    {
        g_game.drag_end = mouse;
    }

    if(g_game.dig_drag_active && g_ui.input.left_down)
    {
        g_game.drag_end = mouse;
    }

    if(g_ui.input.left_released && g_game.dig_drag_active)
    {
        g_game.dig_drag_active = false;
        Game_ApplyDigRect(g_game.drag_start, g_game.drag_end, g_game.dig_erase);
    }

    if(g_ui.input.left_released && g_game.drag_active)
    {
        g_game.drag_active = false;

        F32 dx = g_game.drag_end.x - g_game.drag_start.x;
        F32 dy = g_game.drag_end.y - g_game.drag_start.y;

        if(dx * dx + dy * dy > 36.0f)
        {
            Game_BoxSelect(g_game.drag_start, g_game.drag_end, (B8)g_ui.input.shift_down);
        }
        else
        {
            Game_ClickSelect(mouse, (B8)g_ui.input.shift_down);
        }
    }

    if(g_ui.input.right_pressed)
    {
        if(g_game.build_kind >= 0)
        {
            g_game.build_kind = -1;
        }
        else if(g_game.dig_mode)
        {
            g_game.dig_mode = false;
        }
        else if(!g_game.paused)
        {
            Game_OrderAtMouse(mouse);
        }
    }

    Game_PruneSelection();
}

function B8
Game_Recruit(U8 owner, U8 kind)
{
    if(g_game.result != GameResult_None || g_game.paused)
    {
        return false;
    }

    S32 portal = Game_FindPortal(owner);
    if(portal < 0)
    {
        if(owner == GAME_PLAYER_HUMAN)
        {
            Game_Message("Necesitas un portal");
        }
        return false;
    }

    GamePlayer *p = &g_game.players[owner];
    U32 pop = Game_PopCount(owner);
    U32 cap = Game_PopCap(owner);

    if(pop >= cap)
    {
        if(owner == GAME_PLAYER_HUMAN)
        {
            Game_Message("Limite de poblacion (%u)", cap);
        }
        return false;
    }

    F32 cost_gold = (kind == GameUnitKind_Worker) ? GAME_WORKER_GOLD : GAME_RECRUIT_GOLD;
    F32 cost_food = (kind == GameUnitKind_Worker) ? GAME_WORKER_FOOD : GAME_RECRUIT_FOOD;

    if(p->gold < cost_gold)
    {
        if(owner == GAME_PLAYER_HUMAN)
        {
            Game_Message("Oro insuficiente para reclutar");
        }
        return false;
    }

    if(p->food < cost_food)
    {
        if(owner == GAME_PLAYER_HUMAN)
        {
            Game_Message("Comida insuficiente para reclutar");
        }
        return false;
    }

    GameBuilding *b = &g_game.buildings[portal];
    GameBuildingDef *def = &game_building_defs[b->kind];
    S32 cx = (S32)b->x + def->w / 2;
    S32 cy = (S32)b->y + def->h / 2;

    F32 hp = (kind == GameUnitKind_Worker) ? 45.0f : 80.0f;
    F32 damage = (kind == GameUnitKind_Worker) ? 0.0f : 9.0f;
    F32 speed = (kind == GameUnitKind_Worker) ? 2.6f : 2.0f;

    S32 unit = Game_SpawnUnit(owner, kind, cx, cy, hp, damage, speed);
    if(unit < 0)
    {
        if(owner == GAME_PLAYER_HUMAN)
        {
            Game_Message("Sin espacio junto al portal");
        }
        return false;
    }

    p->gold -= cost_gold;
    p->food -= cost_food;

    if(owner == GAME_PLAYER_HUMAN)
    {
        Game_Message(kind == GameUnitKind_Worker ? "Trabajador reclutado" : "Unidad reclutada");
    }

    return true;
}

//
// WORLD RENDER
//

function void
Game_PushTextCentered(R_DrawList *dl, String8_View text, Vec2F32 center, F32 scale, Vec4F32 color)
{
    Vec2F32 dim = TT_FontMeasureText(&g_font.data, text);
    F32 w = dim.x * scale;
    F32 h = g_font.data.line_height * scale;
    F32 x = Floor(center.x - w * 0.5f);
    F32 baseline = Floor(center.y - h * 0.5f + g_font.data.ascent * scale);

    R_PushTextScaled(dl, &g_font.data, x + 1.5f, baseline + 1.5f, text, scale,
                     V4(0.0f, 0.0f, 0.0f, color.a * 0.55f));
    R_PushTextScaled(dl, &g_font.data, x, baseline, text, scale, color);
}

function void
Game_PushHoverLabel(R_DrawList *dl, Vec2F32 mouse, String8_View text)
{
    if(text.length == 0)
    {
        return;
    }

    Vec2F32 dim = TT_FontMeasureText(&g_font.data, text);
    F32 pad = 7.0f;
    F32 w = dim.x + pad * 2.0f;
    F32 h = dim.y + pad * 2.0f;

    F32 x = mouse.x + 14.0f;
    F32 y = mouse.y + 18.0f;
    F32 max_x = GAME_HUD_X - 8.0f;

    // Prefer below-right; flip above/left if it would leave the map area.
    if(x + w > max_x)
    {
        x = mouse.x - w - 14.0f;
    }
    if(x < 8.0f)
    {
        x = 8.0f;
    }
    if(x + w > max_x)
    {
        x = Max(8.0f, max_x - w);
    }

    if(y + h > (F32)INTERNAL_HEIGHT - 8.0f)
    {
        y = mouse.y - h - 12.0f;
    }
    if(y < 8.0f)
    {
        y = 8.0f;
    }

    R_PushRect(dl, Rng2F32FromXYWH(x, y, w, h), V4(0.04f, 0.05f, 0.07f, 0.94f));

    Vec4F32 border = GAME_COL_BORDER;
    R_PushRect(dl, Rng2F32FromXYWH(x, y, w, 1.0f), border);
    R_PushRect(dl, Rng2F32FromXYWH(x, y + h - 1.0f, w, 1.0f), border);
    R_PushRect(dl, Rng2F32FromXYWH(x, y, 1.0f, h), border);
    R_PushRect(dl, Rng2F32FromXYWH(x + w - 1.0f, y, 1.0f, h), border);

    R_PushText(dl, &g_font.data, Floor(x + pad), Floor(y + pad + g_font.data.ascent),
               text, GAME_COL_TEXT);
}

function void
Game_PushHealthBar(R_DrawList *dl, F32 cx, F32 y, F32 width, F32 frac, Vec4F32 fill)
{
    frac = Clamp(0.0f, frac, 1.0f);
    F32 h = 3.0f;
    R_PushRect(dl, Rng2F32FromXYWH(cx - width * 0.5f, y, width, h),
               V4(0.05f, 0.05f, 0.06f, 0.9f));
    R_PushRect(dl, Rng2F32FromXYWH(cx - width * 0.5f, y, width * frac, h), fill);
}

function Vec4F32
Game_CellColor(GameCell *c, S32 x, S32 y)
{
    Vec4F32 color = GAME_COL_DIRT;

    switch(c->kind)
    {
        case GameCell_Wall:   color = GAME_COL_WALL; break;
        case GameCell_Gold:   color = GAME_COL_GOLD; break;
        case GameCell_Mother: color = GAME_COL_MOTHER; break;
        case GameCell_Floor:
        {
            if(c->owner == GAME_PLAYER_HUMAN)
            {
                color = GAME_COL_CLAIM_HUMAN;
            }
            else if(c->owner == GAME_PLAYER_ENEMY)
            {
                color = GAME_COL_CLAIM_ENEMY;
            }
            else
            {
                color = GAME_COL_FLOOR;
            }
        } break;
        default: break;
    }

    // subtle checker so large areas keep a readable grid
    if(((x ^ y) & 1) != 0)
    {
        color = Vec4F32Scale(color, 0.96f);
    }

    return color;
}

function void
Game_RenderMinimap(R_DrawList *dl)
{
    if(!g_game.minimap)
    {
        return;
    }

    F32 size = GAME_MINIMAP_SIZE;
    F32 x0 = GAME_MINIMAP_MARGIN;
    F32 y0 = (F32)INTERNAL_HEIGHT - GAME_MINIMAP_MARGIN - size;

    R_PushRect(dl, Rng2F32FromXYWH(x0, y0, size, size), V4(0.03f, 0.04f, 0.05f, 0.88f));

    S32 blocks = GAME_GRID_W / GAME_MINIMAP_BLOCK;
    F32 block_px = size / (F32)blocks;

    for(S32 by = 0; by < blocks; by += 1)
    {
        for(S32 bx = 0; bx < blocks; bx += 1)
        {
            U8 kind = GameCell_Dirt;
            U8 owner = GAME_PLAYER_NONE;

            for(S32 yy = 0; yy < GAME_MINIMAP_BLOCK; yy += 1)
            {
                for(S32 xx = 0; xx < GAME_MINIMAP_BLOCK; xx += 1)
                {
                    GameCell *c = &g_game.cells[Game_Idx(bx * GAME_MINIMAP_BLOCK + xx,
                                                         by * GAME_MINIMAP_BLOCK + yy)];
                    if(c->kind == GameCell_Mother)
                    {
                        kind = GameCell_Mother;
                        owner = GAME_PLAYER_NONE;
                    }
                    else if(c->kind == GameCell_Gold)
                    {
                        if(kind != GameCell_Mother)
                        {
                            kind = GameCell_Gold;
                            owner = GAME_PLAYER_NONE;
                        }
                    }
                    else if(c->kind == GameCell_Floor)
                    {
                        if(kind != GameCell_Mother && kind != GameCell_Gold)
                        {
                            kind = GameCell_Floor;
                            owner = c->owner;
                        }
                    }
                    else if(c->kind == GameCell_Wall && kind == GameCell_Dirt)
                    {
                        kind = GameCell_Wall;
                    }
                }
            }

            GameCell sample = {};
            sample.kind = kind;
            sample.owner = owner;
            Vec4F32 color = Game_CellColor(&sample, 0, 0);

            R_PushRect(dl, Rng2F32FromXYWH(x0 + (F32)bx * block_px,
                                           y0 + (F32)by * block_px,
                                           block_px + 0.4f, block_px + 0.4f),
                       color);
        }
    }

    // camera viewport
    F32 cell_px = GAME_TILE_PX * g_game.cam.zoom;
    F32 view_w = (F32)INTERNAL_WIDTH / cell_px;
    F32 view_h = (F32)INTERNAL_HEIGHT / cell_px;
    F32 vx0 = Clamp(0.0f, g_game.cam.x - view_w * 0.5f, (F32)GAME_GRID_W);
    F32 vy0 = Clamp(0.0f, g_game.cam.y - view_h * 0.5f, (F32)GAME_GRID_H);
    F32 vx1 = Clamp(0.0f, g_game.cam.x + view_w * 0.5f, (F32)GAME_GRID_W);
    F32 vy1 = Clamp(0.0f, g_game.cam.y + view_h * 0.5f, (F32)GAME_GRID_H);

    F32 rx0 = x0 + vx0 / (F32)GAME_GRID_W * size;
    F32 ry0 = y0 + vy0 / (F32)GAME_GRID_H * size;
    F32 rx1 = x0 + vx1 / (F32)GAME_GRID_W * size;
    F32 ry1 = y0 + vy1 / (F32)GAME_GRID_H * size;
    F32 rw = Max(1.0f, rx1 - rx0);
    F32 rh = Max(1.0f, ry1 - ry0);
    Vec4F32 view_color = V4(0.95f, 0.97f, 1.0f, 0.85f);

    R_PushRect(dl, Rng2F32FromXYWH(rx0, ry0, rw, 1.0f), view_color);
    R_PushRect(dl, Rng2F32FromXYWH(rx0, ry1 - 1.0f, rw, 1.0f), view_color);
    R_PushRect(dl, Rng2F32FromXYWH(rx0, ry0, 1.0f, rh), view_color);
    R_PushRect(dl, Rng2F32FromXYWH(rx1 - 1.0f, ry0, 1.0f, rh), view_color);

    // portals and units as dots
    for(S32 i = 0; i < GAME_MAX_BUILDINGS; i += 1)
    {
        GameBuilding *b = &g_game.buildings[i];
        if(!b->used || b->kind != GameBuilding_Portal)
        {
            continue;
        }

        GameBuildingDef *def = &game_building_defs[b->kind];
        F32 cx = x0 + ((F32)b->x + (F32)def->w * 0.5f) / (F32)GAME_GRID_W * size;
        F32 cy = y0 + ((F32)b->y + (F32)def->h * 0.5f) / (F32)GAME_GRID_H * size;
        Vec4F32 color = (b->owner == GAME_PLAYER_HUMAN) ? GAME_COL_ACCENT : GAME_COL_BAD;
        R_PushRect(dl, Rng2F32FromXYWH(cx - 2.5f, cy - 2.5f, 5.0f, 5.0f), color);
    }

    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        GameUnit *u = &g_game.units[i];
        if(!u->used)
        {
            continue;
        }

        F32 cx = x0 + u->x / (F32)GAME_GRID_W * size;
        F32 cy = y0 + u->y / (F32)GAME_GRID_H * size;
        Vec4F32 color = (u->kind == GameUnitKind_Worker) ? GAME_COL_WORKER :
                        ((u->owner == GAME_PLAYER_HUMAN) ? GAME_COL_UNIT_HUMAN : GAME_COL_UNIT_ENEMY);
        R_PushRect(dl, Rng2F32FromXYWH(cx - 1.0f, cy - 1.0f, 2.0f, 2.0f), color);
    }

    // frame
    Vec4F32 border = V4(0.40f, 0.45f, 0.52f, 0.95f);
    R_PushRect(dl, Rng2F32FromXYWH(x0, y0, size, 1.0f), border);
    R_PushRect(dl, Rng2F32FromXYWH(x0, y0 + size - 1.0f, size, 1.0f), border);
    R_PushRect(dl, Rng2F32FromXYWH(x0, y0, 1.0f, size), border);
    R_PushRect(dl, Rng2F32FromXYWH(x0 + size - 1.0f, y0, 1.0f, size), border);
}

function void
Game_RenderWorld(R_DrawList *dl)
{
    if(!g_game.inited)
    {
        return;
    }

    F32 cell_px = GAME_TILE_PX * g_game.cam.zoom;
    F32 off_x = (F32)INTERNAL_WIDTH * 0.5f - g_game.cam.x * cell_px;
    F32 off_y = (F32)INTERNAL_HEIGHT * 0.5f - g_game.cam.y * cell_px;

    S32 x0 = (S32)Floor(-off_x / cell_px) - 1;
    S32 x1 = (S32)Floor(((F32)INTERNAL_WIDTH - off_x) / cell_px) + 1;
    S32 y0 = (S32)Floor(-off_y / cell_px) - 1;
    S32 y1 = (S32)Floor(((F32)INTERNAL_HEIGHT - off_y) / cell_px) + 1;

    x0 = MaxS32(0, x0);
    y0 = MaxS32(0, y0);
    x1 = MinS32(GAME_GRID_W - 1, x1);
    y1 = MinS32(GAME_GRID_H - 1, y1);

    //- terrain
    for(S32 y = y0; y <= y1; y += 1)
    {
        for(S32 x = x0; x <= x1; x += 1)
        {
            GameCell *c = &g_game.cells[Game_Idx(x, y)];
            Vec4F32 color = Game_CellColor(c, x, y);
            Rng2F32 rect = Rng2F32FromXYWH((F32)x * cell_px + off_x,
                                           (F32)y * cell_px + off_y,
                                           cell_px + 1.0f, cell_px + 1.0f);
            R_PushRect(dl, rect, color);

            if((c->kind == GameCell_Dirt || c->kind == GameCell_Gold) &&
               (c->flags & GAME_CELL_FLAG_DIG))
            {
                F32 mx = (F32)x * cell_px + off_x + cell_px * 0.5f;
                F32 my = (F32)y * cell_px + off_y + cell_px * 0.5f;
                Vec4F32 dig_color;

                if(c->flags & GAME_CELL_FLAG_DIG_RESERVED)
                {
                    dig_color = V4(1.00f, 0.58f, 0.18f, 0.95f);
                }
                else if(c->kind == GameCell_Gold)
                {
                    dig_color = V4(1.00f, 0.95f, 0.45f, 0.95f);
                }
                else
                {
                    dig_color = GAME_COL_DIG;
                }

                R_PushRect(dl, Rng2F32FromXYWH(mx - 2.0f, my - 2.0f, 4.0f, 4.0f), dig_color);
            }
        }
    }

    //- buildings
    for(S32 i = 0; i < GAME_MAX_BUILDINGS; i += 1)
    {
        GameBuilding *b = &g_game.buildings[i];
        if(!b->used)
        {
            continue;
        }

        GameBuildingDef *def = &game_building_defs[b->kind];
        F32 bx = (F32)b->x * cell_px + off_x;
        F32 by = (F32)b->y * cell_px + off_y;
        F32 bw = (F32)def->w * cell_px;
        F32 bh = (F32)def->h * cell_px;

        Rng2F32 outer = Rng2F32FromXYWH(bx - 1.0f, by - 1.0f, bw + 2.0f, bh + 2.0f);
        Rng2F32 inner = Rng2F32FromXYWH(bx + 2.0f, by + 2.0f, Max(1.0f, bw - 4.0f), Max(1.0f, bh - 4.0f));

        Vec4F32 border = (b->owner == GAME_PLAYER_HUMAN) ? GAME_COL_ACCENT : GAME_COL_BAD;
        if(g_game.selected_building == (U16)(i + 1))
        {
            border = V4(1.0f, 0.90f, 0.35f, 1.0f);
        }

        R_PushRect(dl, outer, border);
        R_PushRect(dl, inner, (b->flash > 0.0f) ? GAME_COL_BUILDING_HI : GAME_COL_BUILDING);

        F32 label_scale = Clamp(0.55f, (cell_px * (F32)MinS32(def->w, def->h)) / 44.0f, 3.0f);
        Game_PushTextCentered(dl, Str8_View_FromCString((char *)def->label),
                              V2(bx + bw * 0.5f, by + bh * 0.5f),
                              label_scale, V4(1.0f, 1.0f, 1.0f, 0.95f));

        if(b->hp < b->max_hp)
        {
            F32 frac = b->hp / b->max_hp;
            Vec4F32 fill = (frac > 0.5f) ? GAME_COL_OK : GAME_COL_BAD;
            Game_PushHealthBar(dl, bx + bw * 0.5f, by + bh - 6.0f, bw - 6.0f, frac, fill);
        }
    }

    //- units
    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        GameUnit *u = &g_game.units[i];
        if(!u->used)
        {
            continue;
        }

        Vec2F32 center = Game_WorldToScreen(V2(u->x, u->y));
        B8 is_worker = (u->kind == GameUnitKind_Worker);
        F32 radius = is_worker ? Max(5.5f, cell_px * 0.36f) : Max(7.0f, cell_px * 0.45f);

        Vec4F32 fill = is_worker ? GAME_COL_WORKER :
                       ((u->owner == GAME_PLAYER_HUMAN) ? GAME_COL_UNIT_HUMAN : GAME_COL_UNIT_ENEMY);
        if(u->flash > 0.0f)
        {
            fill = Vec4F32Lerp(fill, V4(1.0f, 1.0f, 1.0f, 1.0f), 0.65f);
        }

        B8 selected = false;
        for(U32 s = 0; s < g_game.selected_count; s += 1)
        {
            if(g_game.selected_units[s] == (U16)i)
            {
                selected = true;
                break;
            }
        }

        F32 a0 = u->facing;
        F32 a1 = u->facing + 2.55f;
        F32 a2 = u->facing - 2.55f;

        Vec2F32 p0 = V2(center.x + cosf(a0) * radius, center.y + sinf(a0) * radius);
        Vec2F32 p1 = V2(center.x + cosf(a1) * radius, center.y + sinf(a1) * radius);
        Vec2F32 p2 = V2(center.x + cosf(a2) * radius, center.y + sinf(a2) * radius);

        F32 r2 = Max(3.0f, radius - 1.5f);
        Vec2F32 q0 = V2(center.x + cosf(a0) * r2, center.y + sinf(a0) * r2);
        Vec2F32 q1 = V2(center.x + cosf(a1) * r2, center.y + sinf(a1) * r2);
        Vec2F32 q2 = V2(center.x + cosf(a2) * r2, center.y + sinf(a2) * r2);

        Vec4F32 outline = selected ? V4(1.0f, 0.92f, 0.40f, 1.0f) : V4(0.05f, 0.05f, 0.07f, 1.0f);
        R_PushTri(dl, p0, p1, p2, outline);
        R_PushTri(dl, q0, q1, q2, fill);

        if(u->hp < u->max_hp || selected)
        {
            F32 frac = u->hp / u->max_hp;
            Vec4F32 hp_fill = (frac > 0.5f) ? GAME_COL_OK : GAME_COL_BAD;
            Game_PushHealthBar(dl, center.x, center.y - radius - 8.0f, radius * 2.4f, frac, hp_fill);
        }

        if(is_worker && u->dig_target >= 0 && u->dig_target < GAME_GRID_CELLS)
        {
            S32 tx = u->dig_target % GAME_GRID_W;
            S32 ty = u->dig_target / GAME_GRID_W;
            F32 bx = (F32)tx * cell_px + off_x;
            F32 by = (F32)ty * cell_px + off_y;
            GameCell *target = &g_game.cells[u->dig_target];
            F32 frac = 0.0f;
            Vec4F32 fill = GAME_COL_DIG;

            if(target->kind == GameCell_Gold)
            {
                F32 initial = (F32)(target->pad2 > 0 ? target->pad2 : 80);
                frac = Clamp(0.0f, 1.0f - target->gold / initial, 1.0f);
                fill = GAME_COL_GOLD;
            }
            else
            {
                frac = Clamp(0.0f, u->dig_timer / GAME_DIG_SECONDS, 1.0f);
            }

            R_PushRect(dl, Rng2F32FromXYWH(bx + 2.0f, by + 2.0f, Max(1.0f, cell_px - 4.0f), 3.0f),
                       V4(0.05f, 0.05f, 0.06f, 0.9f));
            R_PushRect(dl, Rng2F32FromXYWH(bx + 2.0f, by + 2.0f, Max(1.0f, (cell_px - 4.0f) * frac), 3.0f),
                       fill);
        }

        if(g_game.debug_paths && selected && u->path_len > 1)
        {
            for(U32 p = u->path_index; p < u->path_len; p += 2)
            {
                U16 node = u->path[p];
                Vec2F32 wp = Game_WorldToScreen(V2((F32)(node % GAME_GRID_W) + 0.5f,
                                                   (F32)(node / GAME_GRID_W) + 0.5f));
                R_PushRect(dl, Rng2F32FromXYWH(wp.x - 1.5f, wp.y - 1.5f, 3.0f, 3.0f),
                           V4(0.35f, 0.85f, 1.0f, 0.8f));
            }
        }
    }

    //- hover cell / build ghost / hover label
    B8 over_hud = Game_MouseOverHUD();
    Vec2F32 mouse = g_ui.input.mouse;
    B8 over_minimap = Game_MouseOverMinimap(mouse);
    S32 hover_x = 0;
    S32 hover_y = 0;
    B8 show_hover_label = false;
    char hover_label[160] = {};

    if(!over_hud && !over_minimap && Game_ScreenToCell(mouse, &hover_x, &hover_y))
    {
        Vec2F32 world_mouse = Game_ScreenToWorld(mouse);
        S32 hit_unit = Game_UnitAtWorld(world_mouse);

        if(hit_unit >= 0)
        {
            GameUnit *u = &g_game.units[hit_unit];
            snprintf(hover_label, sizeof(hover_label), "%s%s",
                     Game_UnitKindName(u->kind),
                     (u->owner == GAME_PLAYER_ENEMY) ? " enemigo" : "");
            show_hover_label = true;
        }
        else
        {
            GameBuilding *hover_building = Game_BuildingAtCell(hover_x, hover_y);

            if(hover_building)
            {
                GameBuildingDef *def = &game_building_defs[hover_building->kind];
                snprintf(hover_label, sizeof(hover_label), "%s%s",
                         def->name,
                         (hover_building->owner == GAME_PLAYER_ENEMY) ? " enemigo" : "");
                show_hover_label = true;
            }
            else
            {
                GameCell *c = Game_CellAt(hover_x, hover_y);

                if(c)
                {
                    const char *status = "";

                    if(c->flags & GAME_CELL_FLAG_DIG_RESERVED)
                    {
                        status = (c->kind == GameCell_Gold) ? " - minando" : " - excavando";
                    }
                    else if(c->flags & GAME_CELL_FLAG_DIG)
                    {
                        status = " - marcada";
                    }

                    switch(c->kind)
                    {
                        case GameCell_Wall:
                        {
                            snprintf(hover_label, sizeof(hover_label), "Muro");
                        } break;

                        case GameCell_Gold:
                        {
                            snprintf(hover_label, sizeof(hover_label), "Veta de oro (%.0f oro)%s",
                                     c->gold, status);
                        } break;

                        case GameCell_Mother:
                        {
                            snprintf(hover_label, sizeof(hover_label), "Piedra madre");
                        } break;

                        case GameCell_Floor:
                        {
                            if(c->owner == GAME_PLAYER_HUMAN)
                            {
                                snprintf(hover_label, sizeof(hover_label), "Territorio reclamado");
                            }
                            else if(c->owner == GAME_PLAYER_ENEMY)
                            {
                                snprintf(hover_label, sizeof(hover_label), "Territorio enemigo");
                            }
                            else
                            {
                                snprintf(hover_label, sizeof(hover_label), "Territorio vacio");
                            }
                        } break;

                        default:
                        {
                            snprintf(hover_label, sizeof(hover_label), "Tierra%s", status);
                        } break;
                    }

                    show_hover_label = true;
                }
            }
        }

        if(g_game.build_kind >= 0)
        {
            GameBuildingDef *def = &game_building_defs[g_game.build_kind];
            S32 cx = hover_x - (S32)def->w / 2;
            S32 cy = hover_y - (S32)def->h / 2;

            B8 valid = Game_CanPlace(GAME_PLAYER_HUMAN, (U8)g_game.build_kind, cx, cy) &&
                       g_game.players[GAME_PLAYER_HUMAN].gold >= (F32)def->cost;

            F32 bx = (F32)cx * cell_px + off_x;
            F32 by = (F32)cy * cell_px + off_y;
            F32 bw = (F32)def->w * cell_px;
            F32 bh = (F32)def->h * cell_px;

            Vec4F32 ghost = valid ? V4(0.35f, 0.95f, 0.45f, 0.35f) : V4(0.95f, 0.30f, 0.25f, 0.35f);
            R_PushRect(dl, Rng2F32FromXYWH(bx, by, bw, bh), ghost);
            R_PushRect(dl, Rng2F32FromXYWH(bx, by, bw, 2.0f), valid ? GAME_COL_OK : GAME_COL_BAD);
            R_PushRect(dl, Rng2F32FromXYWH(bx, by + bh - 2.0f, bw, 2.0f), valid ? GAME_COL_OK : GAME_COL_BAD);
            R_PushRect(dl, Rng2F32FromXYWH(bx, by, 2.0f, bh), valid ? GAME_COL_OK : GAME_COL_BAD);
            R_PushRect(dl, Rng2F32FromXYWH(bx + bw - 2.0f, by, 2.0f, bh), valid ? GAME_COL_OK : GAME_COL_BAD);

            F32 label_scale = Clamp(0.55f, (cell_px * (F32)MinS32(def->w, def->h)) / 44.0f, 3.0f);
            Game_PushTextCentered(dl, Str8_View_FromCString((char *)def->label),
                                  V2(bx + bw * 0.5f, by + bh * 0.5f),
                                  label_scale, V4(1.0f, 1.0f, 1.0f, 0.8f));
        }
        else if(g_game.dig_mode)
        {
            GameCell *hover_cell = Game_CellAt(hover_x, hover_y);
            B8 gold = hover_cell && hover_cell->kind == GameCell_Gold;
            B8 workable = hover_cell &&
                          (hover_cell->kind == GameCell_Dirt ||
                           (hover_cell->kind == GameCell_Gold && hover_cell->owner != GAME_PLAYER_ENEMY));
            F32 hx = (F32)hover_x * cell_px + off_x;
            F32 hy = (F32)hover_y * cell_px + off_y;

            Vec4F32 tint = workable ? (gold ? V4(0.95f, 0.82f, 0.25f, 0.25f)
                                            : V4(0.95f, 0.85f, 0.30f, 0.25f))
                                    : V4(0.95f, 0.30f, 0.25f, 0.20f);
            Vec4F32 edge = workable ? (gold ? GAME_COL_GOLD : GAME_COL_DIG) : GAME_COL_BAD;

            R_PushRect(dl, Rng2F32FromXYWH(hx, hy, cell_px, cell_px), tint);
            R_PushRect(dl, Rng2F32FromXYWH(hx, hy, cell_px, 1.0f), edge);
            R_PushRect(dl, Rng2F32FromXYWH(hx, hy + cell_px - 1.0f, cell_px, 1.0f), edge);
            R_PushRect(dl, Rng2F32FromXYWH(hx, hy, 1.0f, cell_px), edge);
            R_PushRect(dl, Rng2F32FromXYWH(hx + cell_px - 1.0f, hy, 1.0f, cell_px), edge);
        }
        else
        {
            F32 hx = (F32)hover_x * cell_px + off_x;
            F32 hy = (F32)hover_y * cell_px + off_y;
            Vec4F32 hover = V4(1.0f, 1.0f, 1.0f, 0.22f);
            R_PushRect(dl, Rng2F32FromXYWH(hx, hy, cell_px, 1.0f), hover);
            R_PushRect(dl, Rng2F32FromXYWH(hx, hy + cell_px - 1.0f, cell_px, 1.0f), hover);
            R_PushRect(dl, Rng2F32FromXYWH(hx, hy, 1.0f, cell_px), hover);
            R_PushRect(dl, Rng2F32FromXYWH(hx + cell_px - 1.0f, hy, 1.0f, cell_px), hover);
        }
    }

    //- order marker
    if(g_game.order_t > 0.0f)
    {
        Vec2F32 marker = Game_WorldToScreen(V2(g_game.order_x, g_game.order_y));
        F32 t = g_game.order_t / 0.55f;
        F32 size = cell_px * (0.18f + 0.10f * t);
        Vec4F32 color = V4(1.0f, 0.90f, 0.35f, t);

        R_PushRect(dl, Rng2F32FromXYWH(marker.x - size, marker.y - size, size * 2.0f, 2.0f), color);
        R_PushRect(dl, Rng2F32FromXYWH(marker.x - size, marker.y + size - 2.0f, size * 2.0f, 2.0f), color);
        R_PushRect(dl, Rng2F32FromXYWH(marker.x - size, marker.y - size, 2.0f, size * 2.0f), color);
        R_PushRect(dl, Rng2F32FromXYWH(marker.x + size - 2.0f, marker.y - size, 2.0f, size * 2.0f), color);
    }

    //- drag selection / dig box
    if(g_game.drag_active || g_game.dig_drag_active)
    {
        Rng2F32 box = Rng2F32Make(g_game.drag_start, g_game.drag_end);
        Vec4F32 fill = g_game.dig_drag_active ? V4(0.95f, 0.82f, 0.25f, 0.18f)
                                              : V4(0.25f, 0.55f, 1.0f, 0.15f);
        Vec4F32 edge = g_game.dig_drag_active ? GAME_COL_DIG
                                              : V4(0.45f, 0.75f, 1.0f, 0.8f);
        R_PushRect(dl, box, fill);
        F32 w = Rng2F32Width(box);
        F32 h = Rng2F32Height(box);
        R_PushRect(dl, Rng2F32FromXYWH(box.p0.x, box.p0.y, w, 1.0f), edge);
        R_PushRect(dl, Rng2F32FromXYWH(box.p0.x, box.p1.y - 1.0f, w, 1.0f), edge);
        R_PushRect(dl, Rng2F32FromXYWH(box.p0.x, box.p0.y, 1.0f, h), edge);
        R_PushRect(dl, Rng2F32FromXYWH(box.p1.x - 1.0f, box.p0.y, 1.0f, h), edge);
    }

    //- minimap (drawn above the selection box, below messages/result)
    Game_RenderMinimap(dl);

    //- centered message
    if(g_game.message_t > 0.0f && g_game.message[0] != '\0')
    {
        String8_View msg = Str8_View_FromCString(g_game.message);
        Vec2F32 dim = TT_FontMeasureText(&g_font.data, msg);
        F32 alpha = Clamp(0.0f, g_game.message_t, 1.0f);
        F32 cx = ((F32)INTERNAL_WIDTH - GAME_HUD_W) * 0.5f;
        F32 box_w = dim.x + 24.0f;
        F32 box_h = dim.y + 12.0f;

        R_PushRect(dl, Rng2F32FromXYWH(cx - box_w * 0.5f, 18.0f, box_w, box_h),
                   V4(0.05f, 0.06f, 0.08f, 0.85f * alpha));
        Game_PushTextCentered(dl, msg, V2(cx, 18.0f + box_h * 0.5f), 1.0f,
                              V4(GAME_COL_TEXT.r, GAME_COL_TEXT.g, GAME_COL_TEXT.b, alpha));
    }

    //- hover label (above the world and minimap, below the result overlay)
    if(show_hover_label)
    {
        Game_PushHoverLabel(dl, mouse, Str8_View_FromCString(hover_label));
    }

    //- result overlay
    if(g_game.result != GameResult_None)
    {
        R_PushRect(dl, Rng2F32FromXYWH(0.0f, 0.0f, (F32)INTERNAL_WIDTH, (F32)INTERNAL_HEIGHT),
                   V4(0.02f, 0.02f, 0.03f, 0.62f));

        const char *title = (g_game.result == GameResult_Win) ? "VICTORIA" : "DERROTA";
        Game_PushTextCentered(dl, Str8_View_FromCString((char *)title),
                              V2((F32)INTERNAL_WIDTH * 0.5f, (F32)INTERNAL_HEIGHT * 0.5f - 30.0f),
                              2.6f, V4(1.0f, 0.95f, 0.75f, 1.0f));
        Game_PushTextCentered(dl, S("F5 para reiniciar"),
                              V2((F32)INTERNAL_WIDTH * 0.5f, (F32)INTERNAL_HEIGHT * 0.5f + 30.0f),
                              1.2f, GAME_COL_TEXT);
    }
}

//
// HUD
//

function void
Game_HUDLine(U32 id, Vec4F32 color, char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    String8_View text = Str8_View_PushFV(g_ui.frame_arena, fmt, args);
    va_end(args);

    String8_View key_text = Str8_View_PushF(g_ui.frame_arena, "###hud_line_%u", id);

    UI_SetNextPad(UI_Em(0.08f));
    UI_SetNextTextColor(color);

    UI_Box *box = UI_BoxMakeFromKey(UI_BoxFlag_DrawText,
                                    UI_KeyFromString(UI_TopParent()->key, key_text));
    box->string = text;
}

function UI_Signal
Game_HUDButton(U32 id, String8_View text, B8 enabled, B8 armed)
{
    UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_EmSize(1.45f, 1.0f));
    UI_SetNextPad(UI_Em(0.24f));
    UI_SetNextBg(armed ? GAME_COL_ARMED : (enabled ? GAME_COL_BUTTON : GAME_COL_BUTTON_DIM));
    UI_SetNextBorderColor(armed ? GAME_COL_ACCENT : GAME_COL_BORDER);
    UI_SetNextTextColor(enabled ? GAME_COL_TEXT : GAME_COL_DIM);

    UI_BoxFlags flags = UI_BoxFlag_DrawBackground |
                        UI_BoxFlag_DrawBorder |
                        UI_BoxFlag_DrawText |
                        UI_BoxFlag_DrawHotEffects |
                        UI_BoxFlag_DrawActiveEffects;

    if(enabled)
    {
        flags |= UI_BoxFlag_Clickable;
    }
    else
    {
        flags |= UI_BoxFlag_Disabled;
    }

    String8_View key_text = Str8_View_PushF(g_ui.frame_arena, "###hud_btn_%u", id);
    UI_Box *box = UI_BoxMakeFromKey(flags, UI_KeyFromString(UI_TopParent()->key, key_text));
    box->string = text;

    return UI_SignalFromBox(box);
}

function void
Game_BuildSelectionPanel(void)
{
    if(g_game.selected_building != 0)
    {
        S32 index = (S32)g_game.selected_building - 1;
        if(index < 0 || index >= GAME_MAX_BUILDINGS || !g_game.buildings[index].used)
        {
            Game_HUDLine(60, GAME_COL_DIM, "Nada seleccionado");
            return;
        }

        GameBuilding *b = &g_game.buildings[index];
        GameBuildingDef *def = &game_building_defs[b->kind];

        Game_HUDLine(60, GAME_COL_TEXT, "Edificio: %s", def->name);
        Game_HUDLine(61, GAME_COL_DIM, "HP %.0f / %.0f", b->hp, b->max_hp);
        Game_HUDLine(62, GAME_COL_DIM, "Dueno: %s",
                     b->owner == GAME_PLAYER_HUMAN ? "jugador" : "enemigo");
        return;
    }

    if(g_game.selected_count > 0)
    {
        S32 index = g_game.selected_units[0];
        if(index < 0 || index >= GAME_MAX_UNITS || !g_game.units[index].used)
        {
            Game_HUDLine(63, GAME_COL_DIM, "Nada seleccionado");
            return;
        }

        GameUnit *u = &g_game.units[index];

        Game_HUDLine(63, GAME_COL_TEXT, "%s x%u", Game_UnitKindName(u->kind), g_game.selected_count);
        Game_HUDLine(64, GAME_COL_DIM, "HP %.0f / %.0f", u->hp, u->max_hp);

        if(u->kind == GameUnitKind_Worker)
        {
            const char *task = "libre";

            if(u->dig_target >= 0 && u->dig_target < GAME_GRID_CELLS)
            {
                GameCell *target = &g_game.cells[u->dig_target];
                task = (target->kind == GameCell_Gold) ? "minar" : "excavar";
            }

            Game_HUDLine(65, GAME_COL_DIM, "Tarea: %s", task);
        }
        else
        {
            Game_HUDLine(65, GAME_COL_DIM, "Dano %.1f", u->damage * Game_DamageMultiplier(GAME_PLAYER_HUMAN));
        }

        Game_HUDLine(66, GAME_COL_DIM, "Estado: %s", Game_UnitStateName(u->state));
        return;
    }

    Game_HUDLine(67, GAME_COL_DIM, "Nada seleccionado");
}

function void
Game_BuildHUD(const R_Metrics *metrics)
{
    GamePlayer *p = &g_game.players[GAME_PLAYER_HUMAN];
    U32 pop = Game_PopCount(GAME_PLAYER_HUMAN);
    U32 pop_cap = Game_PopCap(GAME_PLAYER_HUMAN);
    F32 gold_cap = Game_GoldCap(GAME_PLAYER_HUMAN);
    F32 food_cap = Game_FoodCap(GAME_PLAYER_HUMAN);
    S32 portal = Game_FindPortal(GAME_PLAYER_HUMAN);

    U32 workers = 0;
    U32 melee = 0;
    for(S32 i = 0; i < GAME_MAX_UNITS; i += 1)
    {
        GameUnit *u = &g_game.units[i];
        if(!u->used || u->owner != GAME_PLAYER_HUMAN)
        {
            continue;
        }
        if(u->kind == GameUnitKind_Worker) workers += 1;
        else melee += 1;
    }

    UI_SetNextFlags(UI_BoxFlag_Floating |
                    UI_BoxFlag_DrawBackground |
                    UI_BoxFlag_DrawBorder |
                    UI_BoxFlag_Clip);
    UI_SetNextFixedPos(V2(GAME_HUD_X, 0.0f));
    UI_SetNextPrefSize(Axis2_X, UI_Px(GAME_HUD_W, 1.0f));
    UI_SetNextPrefSize(Axis2_Y, UI_Px((F32)INTERNAL_HEIGHT, 1.0f));
    UI_SetNextPad(0.0f);
    UI_SetNextBg(GAME_COL_PANEL);
    UI_SetNextBorderColor(GAME_COL_BORDER);

    UI_Box *panel = UI_BoxMake(0, S("###hud_panel"));
    UI_Parent(panel)
    {
        UI_SetNextPrefSize(Axis2_X, UI_Pct(1.0f, 1.0f));
        UI_SetNextPrefSize(Axis2_Y, UI_Px((F32)INTERNAL_HEIGHT - 2.0f, 1.0f));
        UI_SetNextPad(UI_Em(0.50f));
        UI_SetNextFlags(UI_BoxFlag_ScrollY | UI_BoxFlag_AllowOverflowY | UI_BoxFlag_Clip);

        UI_Box *content = UI_BoxMake(0, S("###hud_content"));
        UI_Parent(content)
        {
        Game_HUDLine(1, GAME_COL_TEXT, "DUNGEON MVP");
        Game_HUDLine(2, GAME_COL_DIM, "256 x 256 - melee + trabajadores");

        Game_HUDLine(3, GAME_COL_DIM, "RECURSOS");
        Game_HUDLine(4, GAME_COL_TEXT, "Oro %.0f / %.0f    Comida %.0f / %.0f",
                     p->gold, gold_cap, p->food, food_cap);
        Game_HUDLine(5, GAME_COL_TEXT, "Pob %u / %u    Invest %.0f (+%.0f%%)",
                     pop, pop_cap, p->research,
                     (Game_DamageMultiplier(GAME_PLAYER_HUMAN) - 1.0f) * 100.0f);

        Game_HUDLine(20, GAME_COL_DIM, "CONSTRUIR");
        for(U32 kind = 0; kind < GameBuilding_KindCount; kind += 1)
        {
            GameBuildingDef *def = &game_building_defs[kind];
            B8 affordable = p->gold >= (F32)def->cost;
            B8 armed = (g_game.build_kind == (S32)kind);

            String8_View label = Str8_View_PushF(g_ui.frame_arena, "[%u] %s  %u",
                                                kind + 1, def->name, def->cost);
            UI_Signal sig = Game_HUDButton(100 + kind, label, affordable, armed);

            if(ui_clicked(sig))
            {
                g_game.build_kind = armed ? -1 : (S32)kind;
                g_game.dig_mode = false;
            }
        }

        if(g_game.build_kind >= 0)
        {
            Game_HUDLine(25, GAME_COL_ACCENT, "Clic: colocar - Esc: cancelar");
        }

        Game_HUDLine(27, GAME_COL_DIM, "EXCAVAR / MINAR");
        if(ui_clicked(Game_HUDButton(53, S("Marcar trabajo (G)"), true, g_game.dig_mode)))
        {
            g_game.dig_mode = !g_game.dig_mode;
            if(g_game.dig_mode)
            {
                g_game.build_kind = -1;
            }
        }
        if(g_game.dig_mode)
        {
            Game_HUDLine(28, GAME_COL_ACCENT, "Arrastra: marcar - Shift: borrar");
        }

        Game_HUDLine(30, GAME_COL_DIM, "UNIDADES");
        B8 can_recruit = portal >= 0 &&
                         p->gold >= GAME_RECRUIT_GOLD &&
                         p->food >= GAME_RECRUIT_FOOD &&
                         pop < pop_cap;

        if(ui_clicked(Game_HUDButton(50, S("Melee  50 oro + 10 comida"), can_recruit, false)))
        {
            Game_Recruit(GAME_PLAYER_HUMAN, GameUnitKind_Melee);
        }

        B8 can_worker = portal >= 0 &&
                        p->gold >= GAME_WORKER_GOLD &&
                        p->food >= GAME_WORKER_FOOD &&
                        pop < pop_cap;

        if(ui_clicked(Game_HUDButton(52, S("Trabajador  25 oro + 5 comida"), can_worker, false)))
        {
            Game_Recruit(GAME_PLAYER_HUMAN, GameUnitKind_Worker);
        }

        String8_View speed_label = Str8_View_PushF(g_ui.frame_arena, "Velocidad %ux", g_game.time_scale);
        if(ui_clicked(Game_HUDButton(51, speed_label, true, g_game.time_scale > 1)))
        {
            g_game.time_scale = (g_game.time_scale == 1) ? 2 : (g_game.time_scale == 2) ? 4 : 1;
        }

        Game_HUDLine(31, GAME_COL_DIM, "R melee - T trabajador");
        Game_HUDLine(32, GAME_COL_DIM, "Melee %u - Trabajadores %u", melee, workers);

        Game_HUDLine(40, GAME_COL_DIM, "SELECCION");
        Game_BuildSelectionPanel();

        Game_HUDLine(70, GAME_COL_TEXT, "Oleada %u en %.0fs",
                     g_game.wave_number + 1, Max(0.0f, g_game.wave_timer));

        if(g_game.result != GameResult_None)
        {
            Game_HUDLine(71, g_game.result == GameResult_Win ? GAME_COL_OK : GAME_COL_BAD,
                         g_game.result == GameResult_Win ? "VICTORIA - F5 reinicia" : "DERROTA - F5 reinicia");
        }
        else if(g_game.paused)
        {
            Game_HUDLine(72, GAME_COL_ACCENT, "PAUSA");
        }

        Game_HUDLine(80, GAME_COL_DIM, "WASD: camara - rueda: zoom");
        Game_HUDLine(81, GAME_COL_DIM, "Clic: seleccionar - dcho: orden");
        Game_HUDLine(82, GAME_COL_DIM, "Arrastrar: caja - 1-5: construir");
        Game_HUDLine(83, GAME_COL_DIM, "G excavar/minar - T trabajador");
        Game_HUDLine(84, GAME_COL_DIM, "Espacio pausa - V velocidad - M mapa");
        Game_HUDLine(85, GAME_COL_DIM, "F1 paths - F5 reiniciar");

        Game_HUDLine(90, GAME_COL_DIM, "fps %.0f - draws %llu",
                     metrics->fps, (unsigned long long)metrics->draw_calls);
        }

        UI_Scrollbar(content, Axis2_Y);
    }
}

//
// FRAME ENTRY POINT (called from the main loop, like Geo_Build)
//

function void
Game_Build(const R_Metrics *metrics)
{
    Tele_PushFunc();

    if(!g_game.inited && !Game_Init())
    {
        Tele_PopFunc();
        return;
    }

    Game_HandleInput();
    Game_Advance(g_ui.dt);
    Game_PruneSelection();

    UI_Box *root = UI_Root();
    root->bg = V4(0.0f, 0.0f, 0.0f, 0.0f);

    Game_BuildHUD(metrics);

    Tele_PopFunc();
}
