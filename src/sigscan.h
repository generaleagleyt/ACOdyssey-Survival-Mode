#pragma once
#include <cstdint>
#include <vector>

namespace sigscan {
// Finds an IDA-style pattern ("48 8B ?? ...") in the executable sections of the main module.
// Returns the address of the first match and writes the match count to *count.
uintptr_t Find(const char* pattern, int* count = nullptr);
// Every match of the pattern (same search as Find).
std::vector<uintptr_t> FindAll(const char* pattern);
}
