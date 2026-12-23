// Cobalt's saved data: cookies, with the sign-in, and local storage.
// Starboard's own version renames the new file while it is open and after it
// deleted the old one. The console refuses that, and all data is lost.
#include "starboard/common/storage.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <string>

#include "starboard/common/log.h"
#include "starboard/configuration_constants.h"
#include "starboard/shared/starboard/file_storage/storage_internal.h"

namespace {
bool GetPaths(const char* name, std::string* path, std::string* temporary) {
  std::string buffer(kSbFileMaxPath, '\0');
  if (!starboard::shared::starboard::GetStorageFilePath(name, &buffer[0], kSbFileMaxPath)) return false;
  *path = buffer.c_str();
  *temporary = *path + ".temp";
  return true;
}

int OpenFile(const std::string& path) { return open(path.c_str(), O_CREAT | O_RDWR, S_IRUSR | S_IWUSR); }

bool WriteFile(const std::string& path, const char* data, int64_t size) {
  const int file = open(path.c_str(), O_CREAT | O_TRUNC | O_RDWR, S_IRUSR | S_IWUSR);
  if (file < 0) return false;
  bool ok = true;
  while (ok && size > 0) {
    const ssize_t written = write(file, data, size);
    ok = written > 0;
    if (ok) {
      data += written;
      size -= written;
    }
  }
  ok = ok && !fsync(file);
  return !close(file) && ok;
}
}  // namespace

SbStorageRecord SbStorageOpenRecord(SbUser, const char* name) {
  std::string path, temporary;
  if (!GetPaths(name, &path, &temporary)) return kSbStorageInvalidRecord;
  // Without the file, a write was cut off after it deleted the old data. The
  // new data was complete by then.
  struct stat info;
  if (stat(path.c_str(), &info) && !stat(temporary.c_str(), &info)) {
    const bool ok = !rename(temporary.c_str(), path.c_str());
    SB_LOG(INFO) << "Recovered saved data: " << (ok ? "ok" : strerror(errno));
  }
  const int file = OpenFile(path);
  if (file < 0) {
    SB_LOG(ERROR) << "Cannot open saved data: " << strerror(errno);
    return kSbStorageInvalidRecord;
  }
  SbStorageRecord record = new SbStorageRecordPrivate();
  record->file = file;
  if (name) record->name = name;
  return record;
}

bool SbStorageWriteRecord(SbStorageRecord record, const char* data, int64_t size) {
  if (!SbStorageIsValidRecord(record) || !data || size < 0) return false;
  std::string path, temporary;
  if (!GetPaths(record->name.c_str(), &path, &temporary)) return false;
  if (!WriteFile(temporary, data, size)) {
    SB_LOG(ERROR) << "Cannot write saved data: " << strerror(errno);
    unlink(temporary.c_str());
    return false;
  }
  if (record->file >= 0) close(record->file);
  record->file = -1;
  const bool ok = (!unlink(path.c_str()) || errno == ENOENT) && !rename(temporary.c_str(), path.c_str());
  if (!ok) {
    // The next start recovers from the temporary file, if the old one is gone.
    SB_LOG(ERROR) << "Cannot replace saved data: " << strerror(errno);
    struct stat info;
    if (stat(path.c_str(), &info)) return false;
  }
  record->file = OpenFile(path);
  return ok && record->file >= 0;
}
