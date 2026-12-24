// The console's keyboard, between the page, which asks for it, and the main
// thread, which shows it.
#pragma once
#include <string>

// The service that src/loader/keyboard.js opens. It sends UTF-8:
//   "o" and a text  opens the keyboard with this text in it;
//   "r"             asks for the result: nothing while the keyboard is open,
//                   then once "t" and the text, or "c" if there is none.
constexpr char kKeyboardService[] = "com.nyathea.ouncetube.Keyboard";
// Returns whether the message was understood.
bool KeyboardMessage(const std::string& message, std::string* answer);

bool PlatformKeyboardAvailable();
// For the platform. Whether the page wants the keyboard, and then with what.
// Each time it returns true, KeyboardClosed() has to follow.
bool KeyboardWanted(std::string* text);
// `entered` is nullptr if the user cancelled, or if it did not open.
void KeyboardClosed(const char* entered);
