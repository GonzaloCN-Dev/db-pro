#pragma once

#include <string>
#include <vector>

#include "sqlgen.h"

namespace dbp {

struct SqlCompletion {
    std::string label;
    std::string insert_text;
    std::string kind; // "table", "column", "keyword", "function"
};

// Last identifier token at the end of prefix (alphanumeric, '_', '$' or UTF-8 bytes >= 0x80).
std::string completion_token(const std::string &prefix);

// Case-insensitive ranked completions from metadata names and (optionally) SQL keywords/functions.
std::vector<SqlCompletion> sql_completions(const std::vector<std::string> &tables, const std::vector<std::string> &columns,
                                           const std::string &prefix, Dialect dialect, bool sql_keywords = true, size_t limit = 50);

} // namespace dbp
