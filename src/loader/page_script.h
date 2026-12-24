// Runs screen.js, keyboard.js and tizentube.js from content/web/debug_backend in
// each page before the page's own scripts, if they exist. The first two are
// written there first.
#pragma once
#include "image.h"

// After the image is relocated. Does nothing for another build of Cobalt.
void PageScriptInstall(const CobaltImage& image);
bool PageScriptExists();
