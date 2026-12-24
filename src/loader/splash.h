#pragma once
#include <string>
// Before Cobalt starts. If it fails, YouTube's own splash screen is used.
void SplashInstall();
const char* SplashUrl();
// For its test. Returns whether the page is as expected; else nothing changes.
bool SplashAddScript(std::string* page, const std::string& script);
