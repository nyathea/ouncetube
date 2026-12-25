// A forwarder is a title in the HOME Menu that starts an app. Its loader ends
// the process when the app returns to it, which the console reports as a crash.
// https://github.com/ImDella/sw2-nro-forwarder
#pragma once
#include <stddef.h>

#include <string>

// Whether `data` has the settings of a forwarder that starts `app`, a path
// without "sdmc:", and that does not open the homebrew menu after it.
bool ForwarderEnds(const void* data, size_t size, const std::string& app);
