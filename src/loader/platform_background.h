// How the platform reaches the background player (src/background).
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <functional>
#include <string>

#include "../background/protocol.h"

// Of the SD card, without a trailing slash.
std::string PlatformPluginCard();
enum class PluginAction { kStart, kStop, kRestart };
// Waits until it is done, or `cancelled`. Returns "", or for the user what is wrong.
std::string PlatformPluginRun(PluginAction action, const std::function<bool()>& cancelled);
// One of BackgroundCommand. False: the player does not run.
bool PlatformPluginSend(uint32_t command, const void* input, size_t input_size, void* output, size_t output_size);
// kBackgroundSound, on a connection of its own. `samples` is one period or nullptr. One thread uses it.
bool PlatformPluginSound(const int16_t* samples, BackgroundSoundKind kind, BackgroundSoundState* state);
// The connections, for good. No other thread may use them any more.
void PlatformPluginClose();
uint64_t PlatformProcess();
