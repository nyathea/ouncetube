#pragma once
#include <string>

// The text with every IP address in it replaced by [IP]. YouTube puts the
// viewer's into the addresses of videos, and people share their logs.
std::string RedactAddresses(const char* text);
