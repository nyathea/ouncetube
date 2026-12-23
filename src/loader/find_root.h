#pragma once
#include <string>
#include <vector>

// The first directory with libcobalt.img, or "". Logs what it finds; if there
// is none, why, and what the directories hold instead.
std::string FindRoot(const std::vector<std::string>& directories);

// Moves the sign-in and settings of `from`, an older version's folder, to
// `to`. Leaves what is already there alone.
void MoveSavedData(const std::string& from, const std::string& to);
