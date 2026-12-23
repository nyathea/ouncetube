#include "find_root.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "starboard/common/log.h"

std::string FindRoot(const std::vector<std::string>& directories) {
  struct stat info;
  for (const std::string& directory : directories) {
    const std::string path = directory + "/libcobalt.img";
    if (stat(path.c_str(), &info)) {
      SB_LOG(INFO) << "Not at " << path << ": " << strerror(errno);
      continue;
    }
    SB_LOG(INFO) << "Found " << path << ", " << info.st_size << " bytes";
    if (stat((directory + "/content/ssl/certs").c_str(), &info))
      SB_LOG(ERROR) << "The content folder is missing or not complete: " << strerror(errno);
    return directory;
  }
  for (const std::string& directory : directories) {
    DIR* dir = opendir((directory + "/").c_str());
    if (!dir) continue;
    SB_LOG(INFO) << "In " << directory << "/:";
    int count = 0;
    while (const dirent* entry = readdir(dir)) {
      if (++count > 40) break;
      SB_LOG(INFO) << "  " << entry->d_name;
    }
    closedir(dir);
  }
  SB_LOG(ERROR) << "libcobalt.img is not on the SD card. Copy the whole ouncetube folder.";
  return "";
}

void MoveSavedData(const std::string& from, const std::string& to) {
  for (const char* name : {"/storage", "/cache"}) {
    struct stat info;
    if (stat((from + name).c_str(), &info) || !stat((to + name).c_str(), &info)) continue;
    if (rename((from + name).c_str(), (to + name).c_str()))
      SB_LOG(ERROR) << "Cannot move " << from << name << ": " << strerror(errno);
    else
      SB_LOG(INFO) << "Moved " << from << name << " to " << to;
  }
}
