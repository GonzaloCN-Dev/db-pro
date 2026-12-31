#include "test.h"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>

#include <windows.h>

#include "core/core.h"
#include "core/changes.h"
#include "connectors/sqlite_conn.h"
#include "diagnostics.h"
#include "ui_guard.h"
#include "platform.h"

using namespace dbp;
using namespace std::chrono_literals;

TEST(cancel_token_clear_hook_waits_for_inflight_hook)
{
    auto tok = std::make_shared<CancelToken>();
    std::atomic<bool> started { false }, release { false }, cleared { false };
    std::atomic<int> calls { 0 };

    tok->set_hook([&] {
        ++calls;
        started.store(true, std::memory_order_release);
        while (!release.load(std::memory_order_acquire)) std::this_thread::sleep_for(1ms);
    });

    std::thread cancelling([&] { tok->cancel(); });
    while (!started.load(std::memory_order_acquire)) std::this_thread::sleep_for(1ms);

    std::thread clearing([&] {
        tok->clear_hook();
        cleared.store(true, std::memory_order_release);
    });

    std::this_thread::sleep_for(60ms);
    bool returned_while_hook_running = cleared.load(std::memory_order_acquire);

    release.store(true, std::memory_order_release);
    cancelling.join();
    clearing.join();

    CHECK(!returned_while_hook_running); // clear_hook returned while the hook still used the raw handle

    tok->cancel();
    CHECK_EQ(calls.load(), 1); // never fires a cleared hook
}

TEST(cancel_token_serializes_concurrent_cancels)
{
    auto tok = std::make_shared<CancelToken>();
    std::atomic<int> active { 0 }, max_active { 0 }, calls { 0 };
    tok->set_hook([&] {
        int now = ++active;
        int prev = max_active.load();
        while (now > prev && !max_active.compare_exchange_weak(prev, now)) {}
        ++calls;
        std::this_thread::sleep_for(20ms);
        --active;
    });

    std::vector<std::thread> ts;
    for (int i = 0; i < 4; ++i) ts.emplace_back([&] { tok->cancel(); });
    for (auto &t : ts) t.join();

    CHECK_EQ(max_active.load(), 1);
    CHECK(calls.load() >= 1);
    tok->clear_hook();
}

TEST(deadline_joins_its_thread_on_early_destruction)
{
    std::weak_ptr<CancelToken> weak;
    {
        auto tok = std::make_shared<CancelToken>();
        weak = tok;
        Deadline d(tok, 30);
    }
    // The timer thread must not keep the token alive for 30s after Deadline is gone.
    CHECK(weak.expired());
}

TEST(deadline_still_expires_token)
{
    auto tok = std::make_shared<CancelToken>();
    {
        Deadline d(tok, 1);
        std::this_thread::sleep_for(1250ms);
        CHECK(tok->cancelled());
        CHECK(tok->timed_out());
    }
}

TEST(caught_exception_record_is_sanitised)
{
    std::string r = diagnostics::format_caught_exception_record("../bad site\r\npassword=hunter2", "C:\\class\\DbError\r\n", diagnostics::Phase::FetchingPage);
    CHECK(r.find("caught-ui-exception") != std::string::npos);
    CHECK(r.find('\n') == std::string::npos && r.find('\r') == std::string::npos);
    CHECK(r.find("password") == std::string::npos);
    CHECK(r.find("hunter2") == std::string::npos);
    CHECK(r.find("phase=fetching_page") != std::string::npos);
}

TEST(ui_guard_swallows_and_contains_exceptions)
{
    int calls = 0;
    auto f = slint_safe("unit-throw-std", [&]() {
        ++calls;
        throw DbError(ErrKind::Other, "secret-server-password");
    });
    f(); // must never propagate
    CHECK_EQ(calls, 1);

    auto with_args = slint_safe("unit-throw-int", [](int x, int y) -> int {
        if (x > 0) throw x * y; // non-std exception
        return x + y;
    });
    CHECK_EQ(with_args(-3, 5), 2); // normal result untouched
    CHECK_EQ(with_args(3, 4), 0);  // default value on exception
}

TEST(diagnostics_records_multiple_caught_exceptions_without_server_text)
{
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / ("dbpro_diag_test_" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(dir, ec);

    wchar_t prev_env[1024] = {};
    DWORD prev_len = GetEnvironmentVariableW(L"DBPRO_DATA_DIR", prev_env, 1024);
    SetEnvironmentVariableW(L"DBPRO_DATA_DIR", dir.wstring().c_str());

    diagnostics::install_crash_handler();
    auto a = slint_safe("first-site", [] { throw std::runtime_error("connect host=private-db password=abc123"); });
    auto b = slint_safe("second-site", [] { throw 42; });
    a();
    b();

    fs::path log = dir / "logs" / "crashes.log";
    std::ifstream in(log);
    std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    SetEnvironmentVariableW(L"DBPRO_DATA_DIR", prev_len ? prev_env : nullptr);
    diagnostics::install_crash_handler(); // always point global log away from dir before deleting it

    CHECK(content.find("first-site") != std::string::npos);
    CHECK(content.find("second-site") != std::string::npos);
    CHECK(content.find("private-db") == std::string::npos);
    CHECK(content.find("abc123") == std::string::npos);
    int lines = 0;
    for (char c : content) if (c == '\n') ++lines;
    CHECK_EQ(lines, 2);
    fs::remove_all(dir, ec);
}

TEST(sqlite_after_close_throws_connection_kind_not_query_or_crash)
{
    namespace fs = std::filesystem;
    fs::path file = fs::temp_directory_path() / ("dbpro_closed_conn_" + std::to_string(GetCurrentProcessId()) + ".db");
    std::error_code ec;
    fs::remove(file, ec);

    TableMeta meta;
    {
        auto c = connect_sqlite(file.string(), false);
        c->execute("CREATE TABLE t(id INTEGER PRIMARY KEY, name TEXT)", 10, nullptr);
        TableRef ref;
        ref.name = "t";
        meta = c->table_meta(ref);
        c->close();

        auto expect_conn_err = [&](const char *label, auto fn) {
            try {
                fn();
                std::printf("    %s: did not throw after close\n", label);
                CHECK(false);
            } catch (const DbError &e) {
                CHECK(e.kind == ErrKind::Connection);
            }
        };
        expect_conn_err("list_tables", [&] { c->list_tables("", ""); });
        expect_conn_err("table_meta", [&] { c->table_meta(ref); });
        expect_conn_err("fetch_page", [&] { c->fetch_page(meta, {}, nullptr); });
        expect_conn_err("count", [&] { c->count(meta, {}, nullptr); });
        expect_conn_err("execute", [&] { c->execute("SELECT 1", 10, nullptr); });
        expect_conn_err("apply_changes", [&] {
            ChangeSet cs;
            cs.add_insert({ Value::dflt(), Value::text("x") });
            auto built = cs.build(meta, {});
            c->apply_changes(meta, built);
        });
        expect_conn_err("begin", [&] { c->begin(); });
        c->close(); // close is idempotent
    }
    fs::remove(file, ec);
}

TEST(change_set_current_out_of_bounds_returns_missing_value)
{
    ChangeSet cs;
    cs.add_insert({ Value::integer(7) }); // one column insert
    ChangeSet::Rows loaded = { { Value::text("a") } }; // one column loaded row
    CHECK_EQ(cs.current(loaded, 0, 0).s, std::string("a"));
    CHECK_EQ(cs.current(loaded, 1, 0).i, int64_t(7));
    CHECK(cs.current(loaded, 0, 100).kind == Value::Kind::Missing);
    CHECK(cs.current(loaded, 99, 0).kind == Value::Kind::Missing);
}

TEST(cancel_token_second_cancel_does_not_wait_or_rerun_slow_hook)
{
    auto tok = std::make_shared<CancelToken>();
    std::atomic<bool> started { false }, release { false }, second_returned { false };
    std::atomic<int> calls { 0 };
    tok->set_hook([&] {
        ++calls;
        started.store(true, std::memory_order_release);
        while (!release.load(std::memory_order_acquire)) std::this_thread::sleep_for(1ms);
    });

    // Simulates a Deadline thread stuck in a multi-second network KILL/PQcancel.
    std::thread deadline_thread([&] { tok->cancel(); });
    while (!started.load(std::memory_order_acquire)) std::this_thread::sleep_for(1ms);

    // Simulates the UI thread pressing Cancel while that hook is still running.
    std::thread ui_thread([&] { tok->cancel(); second_returned.store(true, std::memory_order_release); });
    std::this_thread::sleep_for(60ms);
    bool ui_blocked = !second_returned.load(std::memory_order_acquire);

    release.store(true, std::memory_order_release);
    deadline_thread.join();
    ui_thread.join();
    int total_calls = calls.load();

    CHECK(!ui_blocked);          // UI thread must never wait behind a slow network cancel hook
    CHECK_EQ(total_calls, 1);    // an already running cancel hook is sufficient; never run it twice
}

TEST(cancel_token_set_hook_waits_for_inflight_clear_hook)
{
    auto tok = std::make_shared<CancelToken>();
    std::atomic<bool> h1_started { false }, release_h1 { false }, clear_done { false }, set_done { false };
    std::atomic<int> h2_calls { 0 };

    tok->set_hook([&] {
        h1_started.store(true, std::memory_order_release);
        while (!release_h1.load(std::memory_order_acquire)) std::this_thread::sleep_for(1ms);
    });
    std::thread runner([&] { tok->cancel(); });
    while (!h1_started.load(std::memory_order_acquire)) std::this_thread::sleep_for(1ms);

    std::thread clearer([&] { tok->clear_hook(); clear_done.store(true, std::memory_order_release); });
    std::this_thread::sleep_for(40ms); // clearer is now inside clear_hook waiting for h1

    std::thread setter([&] {
        tok->set_hook([&] { ++h2_calls; });
        set_done.store(true, std::memory_order_release);
    });
    std::this_thread::sleep_for(50ms);
    bool setter_returned_before_clear_done = set_done.load(std::memory_order_acquire) && !clear_done.load(std::memory_order_acquire);

    release_h1.store(true, std::memory_order_release);
    runner.join();
    clearer.join();
    setter.join();

    // Linearizable order: set_hook must not complete while clear_hook is still clearing (otherwise
    // hook_ == h2 would remain armed after clear_hook returned, violating HookGuard's contract).
    CHECK(!setter_returned_before_clear_done);
    // Since set_hook ran after clear_hook completed and flag_ is already true, h2 fires once immediately.
    CHECK_EQ(h2_calls.load(), 1);
    tok->clear_hook();
    tok->cancel();
    CHECK_EQ(h2_calls.load(), 1); // and clear_hook afterwards leaves nothing armed
}
