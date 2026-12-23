// Lets the picture change size while Cobalt runs, as when the console is docked.
#pragma once
#include "image.h"

// After the image is relocated. Does nothing for another build of Cobalt.
void RenderSizeInstall(const CobaltImage& image);
