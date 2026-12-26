// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <stdint.h>

#include <vector>

enum IconShape { kIconPrevious, kIconPlay, kIconPause, kIconNext, kIconRepeat, kIconRepeatOne };

// size x size pixels of RGBA with smooth edges.
std::vector<uint8_t> DrawIcon(IconShape shape, int size, uint8_t red, uint8_t green, uint8_t blue);
