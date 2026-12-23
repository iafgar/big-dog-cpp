#pragma once

// Iconos embebidos como bitmaps de texto.
//
// Cada icono es una matriz ICON_H x ICON_W de caracteres: '#' pinta el pixel y
// cualquier otra cosa lo deja transparente. Al arrancar se expanden a un atlas
// RGBA (una fila horizontal de iconos) que se sube como textura una sola vez.
//
// Ventajas: cero assets en runtime, editable a ojo en el editor y diffeable.
// Para un set grande conviene migrar a un atlas PNG embebido (stb_image ya está
// disponible), pero para decenas de iconos esto es más simple y directo.

#define ICON_W 8
#define ICON_H 8

enum Icon_Kind : U32
{
    Icon_Play = 0,
    Icon_Pause,
    Icon_Plus,
    Icon_Cross,
    Icon_Check,
    Icon_Menu,

    Icon_Count,
};

// Cada fila debe tener exactamente ICON_W caracteres; se valida al expandir.
global_var const char *g_icon_rows[Icon_Count][ICON_H] =
{
    // Icon_Play
    {
        "........",
        "..##....",
        "..####..",
        "..#####.",
        "..######",
        "..#####.",
        "..####..",
        "..##....",
    },
    // Icon_Pause
    {
        "........",
        "..##.##.",
        "..##.##.",
        "..##.##.",
        "..##.##.",
        "..##.##.",
        "..##.##.",
        "........",
    },
    // Icon_Plus
    {
        "........",
        "...##...",
        "...##...",
        ".######.",
        ".######.",
        "...##...",
        "...##...",
        "........",
    },
    // Icon_Cross
    {
        "........",
        ".#....#.",
        ".##..##.",
        "..####..",
        "..####..",
        ".##..##.",
        ".#....#.",
        "........",
    },
    // Icon_Check
    {
        "........",
        ".......#",
        "......##",
        ".#...##.",
        ".##.##..",
        "..###...",
        "...#....",
        "........",
    },
    // Icon_Menu
    {
        "........",
        "........",
        "########",
        "........",
        "########",
        "........",
        "########",
        "........",
    },
};

static_assert((U32)Icon_Count == ArrayCount(g_icon_rows), "Every Icon_Kind needs its rows in g_icon_rows.");
