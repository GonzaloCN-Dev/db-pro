#pragma once

#include <string>
#include <string_view>

namespace dbp {

// Extracts the markdown section starting at line "# Db Pro <version>" up to the next "---" line or next "# Db Pro " header.
inline std::string extract_version_notes(const std::string &all, const std::string &version)
{
    const std::string marker = "# Db Pro " + version;
    size_t start = 0;
    if (all.rfind(marker, 0) != 0) {
        size_t nl = all.find('\n');
        while (nl != std::string::npos) {
            if (all.compare(nl + 1, marker.size(), marker) == 0 &&
                (nl + 1 + marker.size() == all.size() || all[nl + 1 + marker.size()] == '\r' || all[nl + 1 + marker.size()] == '\n' || all[nl + 1 + marker.size()] == ' ')) {
                start = nl + 1;
                break;
            }
            nl = all.find('\n', nl + 1);
        }
        if (start == 0) {
            if (all.rfind(marker, 0) != 0) return {};
        }
    }
    // Ensure exact version match (e.g. "0.3" must not match header "0.3.0" alone unless followed by space/EOL, handled above).
    if (all.compare(start, marker.size(), marker) != 0) return {};
    size_t end_hdr = all.find('\n', start);
    size_t body = end_hdr == std::string::npos ? all.size() : end_hdr + 1;
    size_t end = all.size();
    size_t pos = body;
    while (pos < all.size()) {
        size_t line_end = all.find('\n', pos);
        if (line_end == std::string::npos) line_end = all.size();
        std::string_view line(all.data() + pos, line_end - pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        if (line == "---" || line.rfind("# Db Pro ", 0) == 0) { end = pos; break; }
        if (line_end == all.size()) break;
        pos = line_end + 1;
    }
    std::string out = all.substr(start, end - start);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r' || out.back() == ' ' || out.back() == '\t')) out.pop_back();
    // Plain-text rendering in Slint Text: strip markdown heading hashes and bold markers.
    std::string clean;
    size_t p = 0;
    while (p <= out.size()) {
        size_t nl = out.find('\n', p);
        if (nl == std::string::npos) nl = out.size();
        std::string line = out.substr(p, nl - p);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        size_t hash = 0;
        while (hash < line.size() && line[hash] == '#') ++hash;
        if (hash > 0 && hash < line.size() && line[hash] == ' ') line.erase(0, hash + 1);
        std::string stripped;
        for (size_t i = 0; i < line.size();) {
            if (i + 1 < line.size() && line[i] == '*' && line[i + 1] == '*') { i += 2; continue; }
            stripped.push_back(line[i++]);
        }
        if (!clean.empty() || !stripped.empty()) {
            if (!clean.empty()) clean.push_back('\n');
            clean += stripped;
        }
        if (nl == out.size()) break;
        p = nl + 1;
    }
    return clean;
}

} // namespace dbp
