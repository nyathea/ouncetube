// Updates from a folder that stands in for GitHub, and what can go wrong.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "sha256.h"
#include "unzip.h"
#include "update.h"

#define CHECK(c) do { if (!(c)) { printf("FAILED line %d: %s\n", __LINE__, #c); return 1; } } while (0)
#define ROOT "/tmp/update_test"
#define APP ROOT "/sd"

static bool Shell(const std::string& command) { return !system(("cd " ROOT " && " + command).c_str()); }
static std::string Read(const std::string& path) {
  std::string text;
  if (FILE* file = fopen(path.c_str(), "rb")) {
    char part[4096];
    while (const size_t size = fread(part, 1, sizeof(part), file)) text.append(part, size);
    fclose(file);
  }
  return text;
}
static bool Exists(const std::string& path) { return !access(path.c_str(), F_OK); }
static bool Is(const std::string& state) { return UpdateMessage("?").find("\"state\":\"" + state + "\"") != std::string::npos; }
static bool Reach(const std::string& state) {
  for (int i = 0; i < 1000; ++i) {
    if (Is(state)) return true;
    usleep(10000);
  }
  printf("%s\n", UpdateMessage("?").c_str());
  return false;
}
// Packs ROOT/new, which holds switch/ouncetube, as version 9.0.0.
static bool Publish(const char* change_sum = "") {
  return Shell(std::string("rm -rf release && mkdir release && python3 /w/tools/make_zip.py new/ouncetube release/ouncetube-9.0.0.zip > /dev/null && "
      "sum=$(sha256sum release/ouncetube-9.0.0.zip | cut -c1-64) && size=$(stat -c %s release/ouncetube-9.0.0.zip) && ") + change_sum +
      " printf '{\"name\":\"x\",\"tag_name\": \"v9.0.0\",\"assets\":[{\"name\":\"other.zip\",\"size\":1,\"digest\":null,\"browser_download_url\":\"\"},"
      "{\"name\":\"ouncetube-9.0.0.zip\",\"uploader\":{\"id\":1},\"size\":%s,\"digest\":\"sha256:%s\",\"browser_download_url\":\"x\"}],"
      "\"body\":\"A \\\\\"new\\\\\" one\\\\r\\\\nx\"}' $size $sum > release/latest");
}
static bool OldIsThere() { return Read(APP "/ouncetube.nro") == "old app" && Read(APP "/libcobalt.img") == "old image" && Read(APP "/storage/settings") == "mine"; }
static bool NewIsThere() {
  return Read(APP "/ouncetube.nro") == "new app" && Read(APP "/libcobalt.img").size() == 3000000 && Read(APP "/more/notes.txt") == "more" &&
         Read(APP "/storage/settings") == "mine" && !Exists(APP "/update");
}
static bool PutOld() { return Shell("rm -rf sd && mkdir -p sd/storage && printf 'old app' > sd/ouncetube.nro && printf 'old image' > sd/libcobalt.img && printf mine > sd/storage/settings"); }

static int Parts() {
  Sha256 empty, abc, million;
  CHECK(empty.Finish() == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  abc.Add("a", 1), abc.Add("bc", 2);
  CHECK(abc.Finish() == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  for (int i = 0; i < 1000; ++i) million.Add(std::string(1000, 'a').data(), 1000);
  CHECK(million.Finish() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

  CHECK(IsNewer("0.15.0", "0.14.1") && IsNewer("0.14.10", "0.14.9") && IsNewer("1.0.0", "0.99.99") && IsNewer("0.15.0", "0.15.0-test3"));
  CHECK(!IsNewer("0.14.1", "0.14.1") && !IsNewer("0.14.1", "0.15.0-test3") && !IsNewer("0.15.0-test3", "0.15.0") && !IsNewer("0.9.0", "0.14.0"));

  CHECK(PutOld() && Publish());
  Release release;
  CHECK(ReadRelease(Read(ROOT "/release/latest"), &release));
  CHECK(release.version == "9.0.0" && release.size > 3000000 && release.sha256.size() == 64);
  for (const char* bad : {"", "{", "{\"tag_name\":", "{\"tag_name\":\"v9.0.0", "{\"tag_name\":\"v9.0.0\"}", "{\"tag_name\":\"v9/../..\",\"assets\":[]}",
                          "{\"tag_name\":\"v9.0.0\",\"assets\":[{\"name\":\"ouncetube-9.0.0.zip\",\"size\":5,\"browser_download_url\":\"\"},{\"digest\":\"sha256:0\"}]}"})
    CHECK(!ReadRelease(bad, &release));

  return 0;
}

// Nothing of the old version changes before the app has closed.
static int Good() {
  CHECK(PutOld() && Publish());
  UpdateMessage("install");
  CHECK(Is("idle"));  // Not checked yet.
  UpdateMessage("check");
  CHECK(Reach("available") && UpdateMessage("?").find("\"version\":\"9.0.0\"") != std::string::npos);
  UpdateMessage("install");
  CHECK(Reach("ready") && OldIsThere());
  UpdateMessage("check");
  UpdateMessage("install");
  CHECK(Is("ready"));
  UpdateStop();
  CHECK(UpdateInstall(APP "/update") && NewIsThere() && !UpdateInstall(APP "/update") && NewIsThere());
  return 0;
}

static int Damaged() {
  CHECK(PutOld() && Publish("sum=$(printf %064d 7);"));
  UpdateMessage("check");
  CHECK(Reach("available"));
  UpdateMessage("install");
  CHECK(Reach("error") && UpdateMessage("?").find("damaged") != std::string::npos && !Exists(APP "/update") && OldIsThere());
  // It can be tried again.
  CHECK(Publish());
  UpdateMessage("check");
  CHECK(Reach("available"));
  UpdateMessage("install");
  CHECK(Reach("ready"));
  return 0;
}

static int NoConnection() {
  CHECK(PutOld() && Shell("rm -rf release"));
  UpdateMessage("check");
  CHECK(Reach("error") && UpdateMessage("?").find("No connection") != std::string::npos && OldIsThere());
  return 0;
}

static int Cancelled() {
  CHECK(PutOld() && Publish());
  UpdateMessage("check");
  CHECK(Reach("available") && !setenv("COBALT_RATE", "300", 1));
  UpdateMessage("install");
  usleep(500000);
  CHECK(Is("downloading") && Exists(APP "/update/update.zip"));
  UpdateMessage("cancel");
  CHECK(Reach("available") && !Exists(APP "/update") && OldIsThere());
  // The app closes in the middle of one.
  UpdateMessage("install");
  usleep(300000);
  UpdateStop();
  CHECK(!UpdateInstall(APP "/update") && !Exists(APP "/update") && OldIsThere());
  return 0;
}

// Power off between any two steps of UpdateInstall(), then a start.
static int PowerOff() {
  const char* const kSteps[] = {
      "mv sd/libcobalt.img sd/update/old-0", "mv sd/update/0 sd/libcobalt.img", "mkdir -p sd/more", "mv sd/update/1 sd/more/notes.txt",
      "mv sd/ouncetube.nro sd/update/old-2", "mv sd/update/2 sd/ouncetube.nro"};
  for (int steps = 0; steps <= 6; ++steps) {
    CHECK(PutOld() && Shell("mkdir sd/update && cp new/ouncetube/libcobalt.img sd/update/0 && cp new/ouncetube/more/notes.txt sd/update/1 && "
        "cp new/ouncetube/ouncetube.nro sd/update/2 && printf '" APP "/libcobalt.img\n" APP "/more/notes.txt\n" APP "/ouncetube.nro\n' > sd/update/ready"));
    for (int i = 0; i < steps; ++i) CHECK(Shell(kSteps[i]));
    CHECK(UpdateInstall(APP "/update") && NewIsThere());
  }
  // One of a download that did not end.
  CHECK(PutOld() && Shell("mkdir sd/update && printf x > sd/update/update.zip && printf x > sd/update/0 && printf x > sd/update/mine"));
  CHECK(!UpdateInstall(APP "/update") && OldIsThere() && Exists(APP "/update/mine") && !Exists(APP "/update/0"));
  return 0;
}

// If one file cannot take its place, the others go back.
static int GoesBack() {
  CHECK(PutOld() && Shell("printf 'in the way' > sd/more && mkdir sd/update && printf a > sd/update/0 && printf b > sd/update/1 && printf c > sd/update/2 && "
      "printf '" APP "/libcobalt.img\n" APP "/ouncetube.nro\n" APP "/more/notes.txt\n' > sd/update/ready"));
  CHECK(!UpdateInstall(APP "/update") && OldIsThere() && !Exists(APP "/update"));
  return 0;
}

static int Zips() {
  std::string error;
  const auto unzip = [&error] {
    (void)!system("rm -rf " ROOT "/out && mkdir " ROOT "/out");
    return Unzip(ROOT "/a.zip", "a/", ROOT "/out", [](int) { return true; }, &error);
  };
  const auto make = [](const char* python) { return Shell(std::string("python3 -c \"import zipfile as z\nf=z.ZipFile('a.zip','w',z.ZIP_DEFLATED)\n") + python + "\nf.close()\""); };
  CHECK(make("f.writestr('a/x','x'*9999999)\nf.writestr('b/y','no')\nf.writestr('a/d/','')\nf.writestr('a/e','')\nf.writestr('a/s','stored',z.ZIP_STORED)"));
  const std::vector<std::string> names = unzip();
  CHECK(names.size() == 3 && names[0] == "x" && names[1] == "e" && names[2] == "s" && error.empty());
  CHECK(Read(ROOT "/out/0") == std::string(9999999, 'x') && Exists(ROOT "/out/1") && Read(ROOT "/out/1").empty() && Read(ROOT "/out/2") == "stored");
  for (const char* name : {"../x", "b/../../x", "/x", "c:x", "b\\\\\\\\x", "./x", ".."}) {
    CHECK(make((std::string("f.writestr('a/") + name + "','x')").c_str()) && unzip().empty() && !error.empty());
  }
  CHECK(make("f.writestr('b/x','x')"));
  CHECK(unzip().empty() && !error.empty());
  // Each byte of a small one changed, and cut anywhere.
  CHECK(make("f.writestr('a/x','some text, some text, some text')"));
  const std::string good = Read(ROOT "/a.zip");
  const auto write = [](const std::string& data) {
    FILE* const file = fopen(ROOT "/a.zip", "wb");
    fwrite(data.data(), 1, data.size(), file);
    fclose(file);
  };
  for (size_t i = 0; i < good.size(); ++i) {
    std::string bad = good;
    bad[i] ^= 0x55;
    write(bad);
    if (!unzip().empty()) CHECK(Read(ROOT "/out/0") == "some text, some text, some text");
    write(good.substr(0, i));
    CHECK(unzip().empty());
  }
  return 0;
}

// Each in a process of its own, as an update stays ready until the app closes.
int main() {
  setenv("TEST_ROOT", APP, 1);
  setenv("COBALT_UPDATE", ROOT "/release", 1);
  CHECK(!system("rm -rf " ROOT " && mkdir -p " ROOT "/new/ouncetube/more"));
  CHECK(Shell("printf 'new app' > new/ouncetube/ouncetube.nro && head -c 3000000 /dev/urandom > new/ouncetube/libcobalt.img && printf more > new/ouncetube/more/notes.txt"));
  int failed = 0;
  for (int (*test)() : {Parts, Good, Damaged, NoConnection, Cancelled, PowerOff, GoesBack, Zips}) {
    fflush(stdout);
    const pid_t child = fork();
    if (!child) {
      const int result = test();
      fflush(stdout);
      _exit(result);
    }
    int result = 1;
    waitpid(child, &result, 0);
    failed |= result;
  }
  if (!failed) puts("update: ok");
  return failed != 0;
}
