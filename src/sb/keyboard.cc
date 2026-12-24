#include "keyboard.h"

#include <mutex>

namespace {
enum State { kNone, kWanted, kOpen, kClosed };
std::mutex g_mutex;
State g_state = kNone;
std::string g_text;  // To open with, or the answer.
}  // namespace

bool KeyboardMessage(const std::string& message, std::string* answer) {
  std::lock_guard<std::mutex> lock(g_mutex);
  answer->clear();
  if (message == "r") {
    if (g_state == kNone) *answer = "c";  // Of a page that is gone, for example.
    if (g_state != kClosed) return true;
    answer->swap(g_text);
    g_state = kNone;
    return true;
  }
  if (message.empty() || message[0] != 'o') return false;
  if (g_state == kOpen) return true;  // There is only one. Its text goes to whoever asks.
  g_text = message.substr(1);
  g_state = kWanted;
  return true;
}

bool KeyboardWanted(std::string* text) {
  std::lock_guard<std::mutex> lock(g_mutex);
  if (g_state != kWanted) return false;
  text->swap(g_text);
  g_text.clear();
  g_state = kOpen;
  return true;
}

void KeyboardClosed(const char* entered) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_text = entered ? std::string("t") + entered : "c";
  g_state = kClosed;
}
