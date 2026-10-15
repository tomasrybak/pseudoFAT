#pragma once

#include <string>
#include <vector>

/**
 * Splits a command line into whitespace-separated tokens, e.g.
 * "  cp  a.txt   /docs/b.txt " -> {"cp", "a.txt", "/docs/b.txt"}.
 * No quoting or escaping: the assignment guarantees syntactically correct
 * input and 8.3 names cannot contain spaces.
 *
 * @param line one command line without the trailing newline
 * @return the tokens; empty for an empty or whitespace-only line
 */
std::vector<std::string> tokenize(const std::string& line);
