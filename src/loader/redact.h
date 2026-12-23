#pragma once
#include <string>

// The text without what tells who wrote the log and what they watched, as
// people share their logs: IP addresses, YouTube's video servers (which tell
// the provider and region), video IDs, and what follows ? or # in links.
std::string RedactLog(const char* text);
