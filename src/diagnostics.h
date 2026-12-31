#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace dbp::diagnostics {

enum class Phase : uint32_t {
    Idle = 0,
    Connecting,
    ListingObjects,
    LoadingTableMetadata,
    FetchingPage,
    RenderingPage,
    SavingChanges,
    Monitoring,
    Exporting,
};

void set_phase(Phase phase) noexcept;
Phase current_phase() noexcept;

// Stable, privacy-safe record formatter. Never pass server, query, row, or credential data here.
std::string format_exception_record(uint32_t code, uintptr_t address, const std::string &module, Phase phase);

// What the previous run left behind. bnormal means it never reached a clean exit (fast-fail, Rust panic,
// process killed, power loss...), which no in-process handler can observe.
struct PreviousSession {
    bool abnormal = false;
    std::string version; // sanitised
    Phase phase = Phase::Idle;
};

std::string format_previous_session_record(const PreviousSession &p);

// Opens the session marker in dir (a small memory-mapped file updated on every phase change, no I/O cost),
// reports how the previous run ended and marks this one as running. Returns what it found.
PreviousSession begin_session(const std::string &dir, const std::string &version);

// Marks the session as ended normally. Call when the app returns from its event loop.
void end_session_clean() noexcept;

// Installs process-level exception and terminate handlers. Writes only exception metadata
// and the last operation phase under the app's local data directory.
void install_crash_handler();

// Privacy-safe record for an exception stopped by the UI guard (never include e.what(), SQL or hosts).
std::string format_caught_exception_record(const std::string &site, const std::string &type_name, Phase phase);

// Appends one caught-ui-exception line to crashes.log. Safe from any thread; never throws.
void record_caught_exception(const std::string &site, const std::string &type_name) noexcept;

// Appends one short lifecycle/breadcrumb line (tag sanitised, no user data) to crashes.log.
void record_event(const std::string &tag) noexcept;

// Allowlist-filtered excerpt of crashes.log for the user-triggered diagnostic report. Never includes SQL or passwords.
std::string read_caught_log_tail(size_t max_lines = 40);

// Formats a privacy-safe diagnostic summary; both driver_lines and log_tail pass strict token filtering.
std::string format_diagnostics_report(const std::string &version, uint32_t abi, const std::vector<std::string> &driver_lines, const std::string &log_tail);

} // namespace dbp::diagnostics
