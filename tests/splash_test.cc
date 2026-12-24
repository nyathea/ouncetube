// The script goes into the splash screen's page.
#include <stdio.h>

#include "splash.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); return 1; } } while (0)

int main() {
  std::string page = "<meta content=\"default-src 'none';\n script-src 'sha256-Ab+/=';\n style-src 'x';\"><body><script>1</script></body>";
  CHECK(SplashAddScript(&page, "two();\n"));
  CHECK(page == "<meta content=\"default-src 'none';\n script-src 'unsafe-inline';\n style-src 'x';\"><body><script>1</script>"
                "<script>\ntwo();\n</script>\n</body>");
  for (const char* other : {"", "<body></body>", "script-src 'a'", "</body> script-src 'a';", "script-src 'a'; <body>"}) {
    std::string same = other;
    CHECK(!SplashAddScript(&same, "x") && same == other);
  }
  puts("splash: ok");
}
