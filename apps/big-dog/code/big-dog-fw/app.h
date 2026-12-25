#pragma once

// Generic frame-loop control shared by an application and the window layer.
// It knows nothing about documents, autosave or any specific UI; an app can
// hook close requests through AppLoop.on_close_request when it needs to.

#include "base.h"

typedef struct AppLoop
{
    U64 now_ms;
    B8 quit_requested;
    B8 needs_frame; // set by input or app actions; cleared before a frame
    B8 (*on_close_request)(void); // optional; null allows the close directly
} AppLoop;

global_var AppLoop g_app_loop = {};

function void
App_RequestFrame(void)
{
    g_app_loop.needs_frame = true;
}

function void
App_RequestQuit(void)
{
    g_app_loop.quit_requested = true;
}

function B8
App_TakeQuitRequest(void)
{
    B8 result = g_app_loop.quit_requested;
    g_app_loop.quit_requested = false;
    return result;
}

function B8
App_RequestWindowClose(void)
{
    if(g_app_loop.on_close_request)
    {
        return g_app_loop.on_close_request();
    }
    return true;
}
