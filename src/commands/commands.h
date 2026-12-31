#pragma once
#include "cli/options.h"

// Each command prints its result as JSON and returns the exit code. Failures throw (see core/error.h).

// window_commands.cpp
int runList(const Args& args);
int runInfo(const Args& args);
int runDialogs(const Args& args);
int runChildren(const Args& args);
int runClose(const Args& args);
int runWindowState(const Args& args); // activate, show, hide, minimize, maximize, restore
int runMove(const Args& args);
int runTopmost(const Args& args);
int runKill(const Args& args);

// element_commands.cpp
int runText(const Args& args);
int runUia(const Args& args);
int runInvoke(const Args& args);

// input_commands.cpp
int runMouse(const Args& args);
int runKey(const Args& args);
int runType(const Args& args);

// capture_commands.cpp
int runShot(const Args& args);
int runScreen(const Args& args);

// unattended_commands.cpp
int runWait(const Args& args);
int runWatch(const Args& args);

// system_commands.cpp
int runStatus(const Args& args);
int runAwake(const Args& args);
int runClip(const Args& args);
int runLaunch(const Args& args);

// test_window.cpp
int runTestWindow(const Args& args);
