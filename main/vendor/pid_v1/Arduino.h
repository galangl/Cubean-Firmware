#pragma once
#include <cstdint>
// Minimal ESP-IDF/host bridge. Set by the controller while holding coreMutex.
namespace cubean_pid_clock { inline uint32_t now=0; }
inline unsigned long millis(){return cubean_pid_clock::now;}
