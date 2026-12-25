#include "quiet.h"

#include <string.h>

namespace {
// A file of Cobalt's and how its message starts.
const struct { const char *file, *text; } kHarmless[] = {
    // For Cobalt's own updates and crash reports, which OunceTube does not have.
    {"util.cc", "Failed to get installation manager extension"},
    {"application.cc", "No crash handler extension"},
    {"application.cc", "Crash handler extension not implemented"},
    // For certified devices.
    {"device_authentication.cc", "Error retrieving certification scope"},
    // Parts that Cobalt has on no device, or only on some.
    {"stack_trace_starboard.cc", "Not implemented reached in bool v8::base::debug::EnableInProcessStackDumping"},
    {"platform-starboard.cc", "Not implemented reached in static bool v8::base::OS::HasLazyCommits"},
    {"log-utils.cc", "Not implemented reached in FILE *v8::internal::Log::Close"},
    {"ev_root_ca_metadata.cc", "Not implemented"},
    {"token.cc", "Got collisions in Token"},
    // When the app closes.
    {"h5vcc_platform_service.cc", "Closing service due to destruction"},
    {"system_window.cc", "Missing SystemWindow"},
    // After a seek. AudioRendererPcm then drops what is too early itself.
    {"decoded_audio_internal.cc", "AdjustForSeekTime failed"},
    // What YouTube asks of newer or other versions of Cobalt.
    {"web_settings.h", "Failed to set EnableHangReporting"},
    {"web_settings.h", "Failed to set MediaSource.EnableUsingMediaSourceBufferedRange"},
    {"media_settings.cc", "Ignore unknown setting with name \"MediaSource.EnableUsingMediaSourceBufferedRange\""},
    {"parsed_mime_info.cc", "Unknown eotf catavision"},  // Made up, to test the answer.
    {"html_element_factory.cc", "Unknown HTML element"},
    {"html_link_element.cc", "<link> has unsupported rel value"},
    {"xml_http_request.cc", "Retrieving responseText while loading"},
    {"window.cc", "In older Cobalt(<19), btoa()"},
    {"csp_delegate.cc", "Page must include Content-Security-Policy"},
};
// In the console of the page: its styles that Cobalt does not know, and more.
const char* const kHarmlessInPage[] = {
    ": error: unsupported property value", ": warning: unsupported value", ": warning: unsupported pseudo-class",
    ": warning: unsupported property ", ": warning: invalid declaration", "i18next::pluralResolver: No Intl support",
};

bool StartsWith(const char* text, const char* start) { return !strncmp(text, start, strlen(start)); }
}  // namespace

// Messages look like "[thread:time:ERROR:util.cc(188)] text".
bool IsForLog(const char* message) {
  const char* const end = strstr(message, ")] ");
  if (*message != '[' || !end) return true;
  const char* file = end;
  while (file > message && file[-1] != ':') --file;
  if (file - message >= 7 && !strncmp(file - 7, ":FATAL:", 7)) return true;
  const char* const text = end + 3;
  for (const auto& harmless : kHarmless) {
    const size_t length = strlen(harmless.file);
    if (!strncmp(file, harmless.file, length) && file[length] == '(' && StartsWith(text, harmless.text)) return false;
  }
  if (!StartsWith(file, "v8c_script_debugger.cc(") || (!StartsWith(text, "[console.error()") && !StartsWith(text, "[console.warn()"))) return true;
  const char* const line_end = strchr(text, '\n');
  for (const char* harmless : kHarmlessInPage) {
    const char* const found = strstr(text, harmless);
    if (found && (!line_end || found < line_end)) return false;
  }
  return true;
}
