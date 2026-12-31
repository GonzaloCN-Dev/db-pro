#include "diagnostics.h"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <thread>

#include <windows.h>
#include <process.h>

#include "platform.h"

namespace dbp::diagnostics {

namespace {

thread_local Phase t_phase = Phase::Idle;
std::atomic<uint32_t> g_last_phase { 0 }; // last phase set on any thread

struct Marker {
    uint32_t magic;
    uint32_t clean; // 1 = ended normally
    std::atomic<uint32_t> phase;
    uint32_t pid;
    char version[32];
};
constexpr uint32_t kMarkerMagic = 0x44425031; // 'DBP1'
Marker *g_marker = nullptr;
// Atomic handle for lock-free SEH-safe readers; old handles are never closed on reopen so a writer
// between load and WriteFile can never hit a closed (and possibly recycled) handle.
std::atomic<HANDLE> g_log { INVALID_HANDLE_VALUE };
std::mutex g_open_mutex; // normal mutex: only taken by install_crash_handler, never in SEH paths

const char *phase_name(Phase phase)
{
    switch (phase) {
    case Phase::Idle: return "idle";
    case Phase::Connecting: return "connecting";
    case Phase::ListingObjects: return "listing_objects";
    case Phase::LoadingTableMetadata: return "table_metadata";
    case Phase::FetchingPage: return "fetching_page";
    case Phase::RenderingPage: return "rendering_page";
    case Phase::SavingChanges: return "saving_changes";
    case Phase::Monitoring: return "monitoring";
    case Phase::Exporting: return "exporting";
    default: return "unknown";
    }
}

std::string safe_module(const std::string &input)
{
    size_t slash = input.find_last_of("/\\");
    std::string name = slash == std::string::npos ? input : input.substr(slash + 1);
    std::string out;
    out.reserve((std::min)(name.size(), size_t(96)));
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7f) break;
        if (out.size() == 96) break;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')
            out.push_back((char)c);
    }
    return out.empty() ? "unknown" : out;
}

void write_record(const std::string &record) noexcept
{
    HANDLE h = g_log.load(std::memory_order_acquire);
    if (h == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME st {};
    GetLocalTime(&st);
    char prefix[64] {};
    int n = std::snprintf(prefix, sizeof prefix, "%04u-%02u-%02uT%02u:%02u:%02u ",
                          st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    // One single WriteFile on a FILE_APPEND_DATA handle so concurrent lines never interleave mid-line.
    std::string line;
    if (n > 0) line.append(prefix, (size_t)n);
    line.append(record);
    line.push_back('\n');
    DWORD written = 0;
    WriteFile(h, line.data(), (DWORD)line.size(), &written, nullptr);
    FlushFileBuffers(h);
}

// Reentrancy guard is thread-local: two threads logging distinct events must both be recorded.
thread_local bool t_in_log = false;

void append_record(const std::string &record) noexcept
{
    if (t_in_log) return;
    t_in_log = true;
    write_record(record);
    t_in_log = false;
}

std::string lower_ascii(std::string s)
{
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool take_lit(const std::string &s, size_t &pos, const std::string &lit)
{
    if (s.compare(pos, lit.size(), lit) != 0) return false;
    pos += lit.size();
    return true;
}

bool tag_char(unsigned char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}

bool take_tok(const std::string &s, size_t &pos, size_t max_len)
{
    size_t start = pos;
    while (pos < s.size() && pos - start < max_len && tag_char((unsigned char)s[pos])) ++pos;
    return pos > start;
}

bool take_hex(const std::string &s, size_t &pos, size_t count)
{
    size_t start = pos;
    while (pos < s.size() && pos - start <= count && std::isxdigit((unsigned char)s[pos])) ++pos;
    return pos - start == count;
}

bool valid_phase_end(const std::string &s, size_t &pos)
{
    size_t start = pos;
    if (!take_tok(s, pos, 32) || pos != s.size()) return false;
    static const std::vector<std::string> phases = { "idle", "connecting", "listing_objects", "table_metadata", "fetching_page",
                                                     "rendering_page", "saving_changes", "monitoring", "exporting", "unknown" };
    std::string p = s.substr(start, pos - start);
    for (const auto &name : phases) if (p == name) return true;
    return false;
}

bool is_safe_log_line(const std::string &line_in)
{
    if (line_in.empty()) return false;
    std::string line = line_in;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    std::string s = line;
    // Optional standard 20-char timestamp prefix "YYYY-MM-DDTHH:MM:SS " written by write_record.
    if (s.size() > 20 && s[4] == '-' && s[7] == '-' && s[10] == 'T' && s[13] == ':' && s[16] == ':' && s[19] == ' ') {
        bool digits_ok = true;
        for (size_t i = 0; i < 19; ++i) {
            if (i == 4 || i == 7 || i == 10 || i == 13 || i == 16) continue;
            if (!std::isdigit((unsigned char)s[i])) digits_ok = false;
        }
        if (digits_ok) s = s.substr(20);
    }

    size_t pos = 0;
    bool ok = false;
    if (s == "event session-exit-clean") {
        ok = true;
    } else if (take_lit(s, pos, "caught-ui-exception site=")) {
        ok = take_tok(s, pos, 64) && take_lit(s, pos, " type=") && take_tok(s, pos, 64) && take_lit(s, pos, " phase=") && valid_phase_end(s, pos);
    } else if (take_lit(s, pos, "exception code=0x")) {
        ok = take_hex(s, pos, 8) && take_lit(s, pos, " address=0x") && take_hex(s, pos, 16) &&
             take_lit(s, pos, " module=") && take_tok(s, pos, 96) && take_lit(s, pos, " phase=") && valid_phase_end(s, pos);
    } else if (take_lit(s, pos, "previous-session abnormal-exit version=")) {
        ok = take_tok(s, pos, 32) && take_lit(s, pos, " phase=") && valid_phase_end(s, pos);
    }
    if (!ok) return false;
    std::string low = lower_ascii(s);
    return low.find("password") == std::string::npos && low.find("select") == std::string::npos;
}

std::string filter_safe_log_lines(const std::string &raw, size_t max_lines)
{
    std::vector<std::string> kept;
    size_t pos = 0;
    while (pos <= raw.size()) {
        size_t nl = raw.find('\n', pos);
        if (nl == std::string::npos) nl = raw.size();
        std::string line = raw.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (is_safe_log_line(line)) {
            kept.push_back(line);
            if (kept.size() > max_lines) kept.erase(kept.begin());
        }
        if (nl == raw.size()) break;
        pos = nl + 1;
    }
    std::string out;
    for (size_t i = 0; i < kept.size(); ++i) {
        if (i) out.push_back('\n');
        out += kept[i];
    }
    return out;
}

std::string safe_tag(const std::string &input)
{
    std::string s = input;
    for (const char *prefix : { "class ", "struct " }) {
        size_t plen = std::strlen(prefix);
        if (s.rfind(prefix, 0) == 0) { s.erase(0, plen); break; }
    }
    std::string out;
    for (unsigned char c : s) {
        if (out.size() == 64) break;
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-') {
            out.push_back((char)c);
        } else if (c == ' ' || c == ':' || c == '\t') {
            continue; // namespace separators / "class " spacing
        } else {
            break; // paths, '=', quotes, control chars end the tag so payloads cannot follow
        }
    }
    return out.empty() ? "unknown" : out;
}

std::string module_for_address(void *address)
{
    MEMORY_BASIC_INFORMATION mbi {};
    if (!address || !VirtualQuery(address, &mbi, sizeof mbi) || !mbi.AllocationBase) return "unknown";
    wchar_t path[MAX_PATH] {};
    DWORD n = GetModuleFileNameW((HMODULE)mbi.AllocationBase, path, MAX_PATH);
    return n ? platform::narrow(std::wstring(path, n)) : "unknown";
}

LONG WINAPI unhandled_exception(EXCEPTION_POINTERS *ep)
{
    uint32_t code = 0;
    uintptr_t address = 0;
    if (ep && ep->ExceptionRecord) {
        code = ep->ExceptionRecord->ExceptionCode;
        address = (uintptr_t)ep->ExceptionRecord->ExceptionAddress;
    }
    append_record(format_exception_record(code, address, module_for_address((void *)address), current_phase()));
    return EXCEPTION_CONTINUE_SEARCH;
}

void report_other(uint32_t code, const char *what) noexcept
{
    append_record(format_exception_record(code, 0, what, Phase(g_last_phase.load())));
}

void abort_signal(int) { report_other(0xE0000002u, "abort"); _exit(3); }
void invalid_parameter(const wchar_t *, const wchar_t *, const wchar_t *, unsigned, uintptr_t) { report_other(0xE0000003u, "invalid-parameter"); _exit(3); }
void purecall() { report_other(0xE0000004u, "pure-virtual-call"); _exit(3); }

void terminate_handler() noexcept
{
    append_record(format_exception_record(0xE0000001u, 0, "std-terminate", current_phase()));
    std::abort();
}

} // namespace

void set_phase(Phase phase) noexcept
{
    t_phase = phase;
    g_last_phase.store((uint32_t)phase, std::memory_order_relaxed);
    if (g_marker) g_marker->phase.store((uint32_t)phase, std::memory_order_relaxed);
}
Phase current_phase() noexcept { return t_phase; }

std::string format_exception_record(uint32_t code, uintptr_t address, const std::string &module, Phase phase)
{
    std::ostringstream out;
    out << "exception code=0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0') << code
        << " address=0x" << std::setw((int)(sizeof(uintptr_t) * 2)) << address
        << " module=" << safe_module(module) << " phase=" << phase_name(phase);
    return out.str();
}

void install_crash_handler()
{
    std::lock_guard<std::mutex> open_lock(g_open_mutex);
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::path(platform::widen(platform::data_dir())) / L"logs";
    std::filesystem::create_directories(dir, ec);
    if (!ec) {
        std::filesystem::path log_path = dir / L"crashes.log";
        // Rotate an oversized previous log so it never grows without bound and old evidence stays readable.
        // FILE_SHARE_DELETE on the handle below lets MoveFileExW succeed even if another instance has it open.
        std::error_code sec;
        if (std::filesystem::file_size(log_path, ec) > 512 * 1024) {
            MoveFileExW(log_path.c_str(), (dir / L"crashes.prev.log").c_str(), MOVEFILE_REPLACE_EXISTING);
        }
        HANDLE h = CreateFileW(log_path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) g_log.store(h, std::memory_order_release);
    }
    SetUnhandledExceptionFilter(unhandled_exception);
    std::set_terminate(terminate_handler);
    std::signal(SIGABRT, abort_signal);
    _set_invalid_parameter_handler(invalid_parameter);
    _set_purecall_handler(purecall);
    ULONG guarantee = 64 * 1024; // leave room for the handler to run after a stack overflow
    SetThreadStackGuarantee(&guarantee);
}

std::string format_previous_session_record(const PreviousSession &p)
{
    return std::string("previous-session abnormal-exit version=") + safe_module(p.version) + " phase=" + phase_name(p.phase);
}

PreviousSession begin_session(const std::string &dir, const std::string &version)
{
    PreviousSession prev;
    std::error_code ec;
    std::filesystem::path p = std::filesystem::path(platform::widen(dir)) / L"session.marker";
    std::filesystem::create_directories(p.parent_path(), ec);
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return prev;
    LARGE_INTEGER size {};
    GetFileSizeEx(f, &size);
    bool existed = size.QuadPart >= (LONGLONG)sizeof(Marker);
    HANDLE map = CreateFileMappingW(f, nullptr, PAGE_READWRITE, 0, sizeof(Marker), nullptr);
    CloseHandle(f);
    if (!map) return prev;
    auto *m = (Marker *)MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Marker));
    CloseHandle(map);
    if (!m) return prev;
    if (existed && m->magic == kMarkerMagic && m->clean == 0) {
        prev.abnormal = true;
        prev.phase = (Phase)m->phase.load();
        prev.version.assign(m->version, strnlen(m->version, sizeof m->version));
    }
    m->magic = kMarkerMagic;
    m->clean = 0;
    m->phase.store(0);
    m->pid = GetCurrentProcessId();
    std::memset(m->version, 0, sizeof m->version);
    std::strncpy(m->version, version.c_str(), sizeof m->version - 1);
    g_marker = m;
    if (prev.abnormal) write_record(format_previous_session_record(prev));
    return prev;
}

void end_session_clean() noexcept
{
    if (g_marker) {
        g_marker->clean = 1;
        FlushViewOfFile(g_marker, 0);
    }
    record_event("session-exit-clean");
}

std::string format_caught_exception_record(const std::string &site, const std::string &type_name, Phase phase)
{
    return std::string("caught-ui-exception site=") + safe_tag(site) + " type=" + safe_tag(type_name) + " phase=" + phase_name(phase);
}

void record_caught_exception(const std::string &site, const std::string &type_name) noexcept
{
    append_record(format_caught_exception_record(site, type_name, current_phase()));
}

void record_event(const std::string &tag) noexcept
{
    append_record(std::string("event ") + safe_tag(tag));
}

std::string read_caught_log_tail(size_t max_lines)
{
    if (max_lines == 0) return {};
    namespace fs = std::filesystem;
    fs::path p = fs::path(platform::widen(platform::data_dir())) / L"logs" / L"crashes.log";
    std::error_code ec;
    uintmax_t sz = fs::file_size(p, ec);
    if (ec || sz == 0) return {};
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    constexpr uintmax_t kWindow = 64 * 1024;
    uintmax_t offset = sz > kWindow ? sz - kWindow : 0;
    if (offset > 0) f.seekg((std::streamoff)offset);
    std::string raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (offset > 0) {
        size_t nl = raw.find('\n');
        raw = nl == std::string::npos ? std::string() : raw.substr(nl + 1);
    }
    return filter_safe_log_lines(raw, max_lines);
}

std::string format_diagnostics_report(const std::string &version, uint32_t abi, const std::vector<std::string> &driver_lines, const std::string &log_tail)
{
    std::ostringstream out;
    out << "Db Pro diagnostics version=" << safe_module(version) << " abi=" << abi << "\n";
    size_t n = 0;
    for (auto line : driver_lines) {
        if (n >= 16) break;
        for (char &c : line) if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        if (line.size() > 200) line.resize(200);
        std::string low = lower_ascii(line);
        if (line.empty() || low.find("password") != std::string::npos || low.find("select") != std::string::npos) continue;
        out << "driver: " << line << "\n";
        ++n;
    }
    std::string tail = filter_safe_log_lines(log_tail, 50);
    out << "--- recent crash/caught log ---\n" << tail;
    if (!tail.empty()) out << "\n";
    return out.str();
}

} // namespace dbp::diagnostics
