#include "sqlcomplete.h"

#include <algorithm>
#include <cctype>
#include <set>

namespace dbp {

namespace {

std::string lower(std::string s)
{
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool tok_char(unsigned char c)
{
    return std::isalnum(c) || c == '_' || c == '$' || c >= 0x80;
}

bool bare_ident(const std::string &s)
{
    if (s.empty()) return false;
    unsigned char c0 = (unsigned char)s[0];
    if (!(std::isalpha(c0) || c0 == '_')) return false;
    for (size_t i = 1; i < s.size(); ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!(std::isalnum(c) || c == '_')) return false;
    }
    return true;
}

const std::set<std::string> &keyword_set()
{
    static const std::set<std::string> k = {
        "select", "from", "where", "group", "order", "having", "limit", "offset", "insert", "into", "values", "update", "set", "delete",
        "create", "table", "alter", "drop", "join", "inner", "left", "right", "full", "outer", "cross", "on", "as", "and", "or", "not",
        "null", "is", "in", "exists", "between", "like", "ilike", "distinct", "case", "when", "then", "else", "end", "union", "all", "by",
        "asc", "desc", "primary", "key", "foreign", "references", "index", "view", "begin", "commit", "rollback", "with", "over", "partition"
    };
    return k;
}

const char *const kKeywords[] = {
    "SELECT", "FROM", "WHERE", "GROUP", "ORDER", "BY", "HAVING", "LIMIT", "OFFSET", "INSERT", "INTO", "VALUES", "UPDATE", "SET", "DELETE",
    "CREATE", "TABLE", "ALTER", "DROP", "JOIN", "INNER", "LEFT", "RIGHT", "FULL", "OUTER", "CROSS", "ON", "AS", "AND", "OR", "NOT",
    "NULL", "IS", "IN", "EXISTS", "BETWEEN", "LIKE", "ILIKE", "DISTINCT", "CASE", "WHEN", "THEN", "ELSE", "END", "UNION", "ALL",
    "ASC", "DESC", "PRIMARY", "KEY", "FOREIGN", "REFERENCES", "INDEX", "VIEW", "BEGIN", "COMMIT", "ROLLBACK", "WITH", "OVER", "PARTITION", "TRUE", "FALSE"
};

const char *const kFunctions[] = {
    "COUNT", "SUM", "AVG", "MIN", "MAX", "COALESCE", "NULLIF", "CAST", "CONVERT", "SUBSTRING", "LENGTH", "UPPER", "LOWER", "TRIM", "CONCAT",
    "NOW", "CURRENT_TIMESTAMP", "CURRENT_DATE", "DATE_TRUNC", "EXTRACT", "ROUND", "ABS", "FLOOR", "CEIL", "GREATEST", "LEAST"
};

bool clean_name(const std::string &s)
{
    if (s.empty()) return false;
    for (unsigned char c : s) if (c < 0x20 || c == 0x7f) return false;
    return true;
}

} // namespace

std::string completion_token(const std::string &prefix)
{
    size_t i = prefix.size();
    while (i > 0 && tok_char((unsigned char)prefix[i - 1])) --i;
    return prefix.substr(i);
}

std::vector<SqlCompletion> sql_completions(const std::vector<std::string> &tables, const std::vector<std::string> &columns,
                                           const std::string &prefix, Dialect dialect, bool sql_keywords, size_t limit)
{
    struct Cand { std::string label, low, insert, kind; int score, prio; };
    std::vector<Cand> cands;
    std::string tok = lower(completion_token(prefix));

    auto add = [&](const std::string &label, const std::string &insert, const std::string &kind, int prio) {
        if (!clean_name(label)) return;
        std::string low = lower(label);
        int score = 0;
        if (!tok.empty()) {
            if (low.rfind(tok, 0) == 0) score = 0;
            else if (low.find(tok) != std::string::npos) score = 1;
            else return;
        }
        cands.push_back({ label, low, insert, kind, score, prio });
    };

    for (const auto &t : tables) {
        if (!clean_name(t) || t.size() > 200) continue;
        if (bare_ident(t) && !keyword_set().count(lower(t))) add(t, t, "table", 0);
        else add(t, quote_ident(dialect, t), "table", 0);
    }
    for (const auto &c : columns) {
        if (!clean_name(c) || c.size() > 200) continue;
        if (bare_ident(c) && !keyword_set().count(lower(c))) add(c, c, "column", 1);
        else add(c, quote_ident(dialect, c), "column", 1);
    }
    if (sql_keywords) {
        for (const char *k : kKeywords) add(k, k, "keyword", 2);
        for (const char *f : kFunctions) add(f, std::string(f) + "(", "function", 3);
    }

    std::stable_sort(cands.begin(), cands.end(), [tok](const Cand &a, const Cand &b) {
        if (a.score != b.score) return a.score < b.score;
        if (a.prio != b.prio) return a.prio < b.prio;
        if (!tok.empty()) return a.low < b.low;
        return false; // preserve curated keyword/function order when no prefix filter
    });

    std::vector<SqlCompletion> out;
    std::set<std::string> seen;
    for (auto &c : cands) {
        if (out.size() >= limit) break;
        std::string key = c.kind + "|" + c.low;
        if (!seen.insert(key).second) continue;
        out.push_back({ c.label, c.insert, c.kind });
    }
    return out;
}

} // namespace dbp
