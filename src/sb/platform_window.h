#pragma once
#include "starboard/window.h"
// Cobalt's window while it exists, or kSbWindowInvalid. From any thread.
SbWindow CurrentWindow();
// Its size now. False without a window. From any thread.
bool WindowSize(int* width, int* height);
// Returns whether that is a change.
bool WindowSetSize(int width, int height);
