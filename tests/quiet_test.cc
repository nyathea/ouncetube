// Which messages the log leaves out.
#include <stdio.h>

#include "quiet.h"

int main() {
  static const struct { bool wanted; const char* message; } kCases[] = {
      {false, "[cobalt/6:1225/003517.909261:ERROR:util.cc(188)] Failed to get installation manager extension, getting the path.\n"},
      {false, "[1225/003517.908088:ERROR:util.cc(188)] Failed to get installation manager extension, getting the path.\n"},
      {false, "[cobalt/6:1225/003517.980896(UTC):ERROR:application.cc(628)] Crash handler extension not implemented, at least\n"},
      {false, "[M/50:1/2.3:WARNING:html_element_factory.cc(178)] Unknown HTML element: <iframe>.\n"},
      {false, "[M/50:1/2.3:ERROR:v8c_script_debugger.cc(393)] [console.error(): https://a/b Line 4, Col 2] [object HTMLStyleElement]:1:2: error: unsupported property value for animation\n...x\n   ^\n"},
      {false, "[M/50:1/2.3:ERROR:v8c_script_debugger.cc(393)] [console.error()] i18next::pluralResolver: No Intl support, please\n"},
      {false, "[/5:1/2.3(UTC):WARNING:decoded_audio_internal.cc(119)] AdjustForSeekTime failed for seeking_to_time: 1\n"},
      // The same text from elsewhere, other text of the same file, and fatal ones.
      {true, "[M/50:1/2.3:ERROR:other_util.cc(1)] Failed to get installation manager extension\n"},
      {true, "[M/50:1/2.3:ERROR:util.cc(217)] Failed to get the Evergreen version. Defaulting to 1.0.0.\n"},
      {true, "[M/50:1/2.3:FATAL:util.cc(188)] Failed to get installation manager extension\n"},
      {true, "[M/50:1/2.3:ERROR:v8c_script_debugger.cc(393)] [console.error()] TypeError: x is undefined\n"},
      {true, "[M/50:1/2.3:ERROR:v8c_script_debugger.cc(393)] [console.error()] TypeError\nx: warning: unsupported value\n"},
      {true, "[M/50:1/2.3:INFO:v8c_script_debugger.cc(390)] [console.info()] a: warning: unsupported value\n"},
      {true, "[M/50:1/2.3:WARNING:ev_root_ca_metadata.cc(118)"}, {true, ""}, {true, "\n"}, {true, ")] "}, {true, "[)] "},
      {true, "Failed to get installation manager extension\n"},
  };
  int failed = 0;
  for (const auto& c : kCases) {
    if (IsForLog(c.message) != c.wanted && ++failed) printf("FAILED: %s\n", c.message);
  }
  if (!failed) puts("quiet: ok");
  return failed != 0;
}
