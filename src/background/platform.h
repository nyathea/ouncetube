// What the background player needs from the system it runs on.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

namespace background {
constexpr int kRate = 48000;
// As SW2Tide has it: a few long ones. Frames of two samples, 64 ms. The app's are shorter.
constexpr int kPeriod = 3072, kPeriods = 4, kMostPeriods = 8;

struct Request {
  std::string url;
  std::vector<std::string> headers;
  std::string body;  // Not empty: POST.
};
// Returns the HTTP status, or 0 without a connection, also when it broke off.
// Stops with 0 once `cancelled` says so. `receive` gets the answer in pieces.
int Fetch(const Request& request, const std::function<void(const char*, size_t)>& receive, const std::function<bool()>& cancelled);

bool SoundOpen();
void SoundClose();
void SoundMute();  // Before that, so that it does not click.
// At most kPeriod frames, and at most kMostPeriods of these at the same time.
bool SoundQueue(const int16_t* samples, int frames);
int SoundFinished();  // How many of them, since this was asked last.
void SoundFlush();    // Those that wait need not be played.
void SoundThreadStarted();

// The program ID of the application that runs, also when it is suspended. 0 is none.
uint64_t Application();

void Log(const char* format, ...) __attribute__((format(printf, 1, 2)));
}  // namespace background
