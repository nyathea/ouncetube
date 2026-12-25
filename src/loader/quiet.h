#pragma once

// Whether a message is for the log: false for those that Cobalt writes at every
// start or on every page here, and that mean nothing for OunceTube.
bool IsForLog(const char* message);
