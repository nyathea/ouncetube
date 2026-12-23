#pragma once
#include "starboard/window.h"
// Cobalt's window while it exists, or kSbWindowInvalid. From any thread.
SbWindow CurrentWindow();
