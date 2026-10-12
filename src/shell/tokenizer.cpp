#include "shell/tokenizer.hpp"

#include <cctype>

std::vector<std::string> tokenize(const std::string& line) {
    std::vector<std::string> tokens;
    std::size_t i = 0;
    std::size_t start_index = 0;

    while (i < line.length()) {

        // Check if the current character is whitespace
        if (std::isspace(static_cast<unsigned char>(line[i]))) {

            if (start_index < i) {
                std::string token = line.substr(start_index, i - start_index);
                tokens.push_back(token);
            }
            start_index = i + 1;
        }

        i++;
    }

    // Handle the last token if it exists
    if (start_index < i) {
        std::string token = line.substr(start_index, i - start_index);
        tokens.push_back(token);
    }


    return tokens;
}
