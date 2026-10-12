#pragma once

#include <string>
#include <vector>

// Splits a command line into whitespace-separated tokens, e.g.
// "  cp  a.txt   /docs/b.txt " -> {"cp", "a.txt", "/docs/b.txt"}.
// An empty or whitespace-only line yields an empty vector. No quoting or
// escaping: the assignment guarantees syntactically correct input and 8.3
// names cannot contain spaces.
std::vector<std::string> tokenize(const std::string& line);
