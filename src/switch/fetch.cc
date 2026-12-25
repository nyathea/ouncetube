// Downloads through the console's own TLS, with the devkit's curl.
#include <curl/curl.h>

#include <mutex>

#include "starboard/common/log.h"
#include "update.h"

namespace {
using Write = std::function<bool(const char*, size_t)>;
size_t Receive(char* data, size_t, size_t size, void* write) { return (*static_cast<const Write*>(write))(data, size) ? size : 0; }
// Also comes when no data does, so that a cancel is noticed.
int Progress(void* write, curl_off_t, curl_off_t, curl_off_t, curl_off_t) { return !(*static_cast<const Write*>(write))("", 0); }
}  // namespace

std::string PlatformFetch(const std::string& url, const Write& write) {
  static std::once_flag once;
  std::call_once(once, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });
  CURLcode result = CURLE_FAILED_INIT;
  long status = 0;
  // Our certificates (see the Makefile), then the console's. It checks the
  // server with either.
  for (const char* certificates : {"romfs:/update.pem", static_cast<const char*>(nullptr)}) {
    CURL* const curl = curl_easy_init();
    if (!curl) break;
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "OunceTube/" VERSION);
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_CAINFO, certificates);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
    curl_easy_setopt(curl, CURLOPT_BUFFERSIZE, 256L << 10);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, Receive);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &write);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, Progress);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &write);
    result = curl_easy_perform(curl);
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_off_t speed = 0;
    curl_easy_getinfo(curl, CURLINFO_SPEED_DOWNLOAD_T, &speed);
    curl_easy_cleanup(curl);
    SB_LOG(INFO) << "Download: " << curl_easy_strerror(result) << ", HTTP " << status << ", " << speed / 1024 << " KB/s, "
                 << (certificates ? "our" : "the console's") << " certificates";
    if (result != CURLE_PEER_FAILED_VERIFICATION && result != CURLE_SSL_CACERT_BADFILE && result != CURLE_SSL_CONNECT_ERROR) break;
  }
  if (result == CURLE_OK) return "";
  if (result == CURLE_WRITE_ERROR || result == CURLE_ABORTED_BY_CALLBACK) return "Cancelled";
  return "No connection to GitHub (" + std::to_string(result) + (status >= 400 ? ", " + std::to_string(status) : "") + ")";
}
