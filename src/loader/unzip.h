#pragma once
#include <functional>
#include <string>
#include <vector>

// Unpacks the files of a zip whose names begin with `prefix` as folder/0,
// folder/1... and returns their names without it, in that order. `progress` gets
// percent and returns whether to go on. On failure `error` says why.
std::vector<std::string> Unzip(const std::string& zip, const std::string& prefix, const std::string& folder,
                               const std::function<bool(int percent)>& progress, std::string* error);
