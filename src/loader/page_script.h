// Runs content/web/debug_backend/tizentube.js in each page before the page's
// own scripts, if that file exists.
#pragma once
#include "image.h"

// After the image is relocated. Does nothing for another build of Cobalt.
void PageScriptInstall(const CobaltImage& image);
bool PageScriptExists();
