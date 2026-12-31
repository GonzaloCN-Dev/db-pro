#include "test.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>

#include <windows.h>

#include "store.h"
#include "core/core.h"
#include "diagnostics.h"
#include "drivers/driver_manager.h"
#include "drivers/driver_api.h"

static void set_env_w(const wchar_t *k, const std::wstring &v)
{
    if (v.empty()) SetEnvironmentVariableW(k, nullptr);
    else SetEnvironmentVariableW(k, v.c_str());
}

struct EnvPairGuard {
    std::wstring a_name, b_name, a_old, b_old;
    bool a_had = false, b_had = false;
    EnvPairGuard(const wchar_t *an, const std::wstring &av, const wchar_t *bn, const std::wstring &bv)
        : a_name(an), b_name(bn)
    {
        wchar_t buf[MAX_PATH * 2] = {};
        DWORD n = GetEnvironmentVariableW(an, buf, (DWORD)(sizeof buf / sizeof(buf[0])));
        if (n) { a_had = true; a_old.assign(buf, n); }
        n = GetEnvironmentVariableW(bn, buf, (DWORD)(sizeof buf / sizeof(buf[0])));
        if (n) { b_had = true; b_old.assign(buf, n); }
        set_env_w(an, av);
        set_env_w(bn, bv);
    }
    ~EnvPairGuard()
    {
        set_env_w(a_name.c_str(), a_had ? a_old : std::wstring());
        set_env_w(b_name.c_str(), b_had ? b_old : std::wstring());
    }
};

using namespace dbp;
namespace fs = std::filesystem;

static fs::path fresh_rel_dir(const char *tag)
{
    fs::path d = fs::temp_directory_path() / (std::string("dbpro_rel_") + tag + "_" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(d, ec);
    fs::create_directories(d);
    return d;
}

TEST(profile_connect_timeout_defaults_clamps_and_persists)
{
    fs::path dir = fresh_rel_dir("ctout");
    {
        Store s(dir.string());
        Profile p;
        p.id = "p1";
        p.name = "Test";
        p.engine = "postgres";
        p.host = "localhost";
        p.connect_timeout = 25;
        s.upsert(p);
        CHECK(s.save());
    }
    {
        Store s(dir.string());
        s.load();
        CHECK_EQ(s.profiles.size(), size_t(1));
        CHECK_EQ(s.profiles[0].connect_timeout, 25);
    }
    // Hand-written JSON from an older version (no connect_timeout) or invalid values.
    {
        std::ofstream f(dir / "connections.json");
        f << R"({"version":1,"profiles":[
            {"id":"old","name":"Old","engine":"mysql"},
            {"id":"zero","name":"Zero","engine":"mssql","connect_timeout":0},
            {"id":"big","name":"Big","engine":"postgres","connect_timeout":9999}
        ]})";
    }
    {
        Store s(dir.string());
        s.load();
        CHECK_EQ(s.profiles.size(), size_t(3));
        CHECK_EQ(s.profiles[0].connect_timeout, 10);
        CHECK_EQ(s.profiles[1].connect_timeout, 1);
        CHECK_EQ(s.profiles[2].connect_timeout, 120);
    }
    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST(mongo_connect_timeout_opts_clamps_and_formats)
{
    CHECK_EQ(mongo_connect_timeout_opts(10), std::string("connectTimeoutMS=10000&serverSelectionTimeoutMS=10000"));
    CHECK_EQ(mongo_connect_timeout_opts(0), std::string("connectTimeoutMS=1000&serverSelectionTimeoutMS=1000"));
    CHECK_EQ(mongo_connect_timeout_opts(500), std::string("connectTimeoutMS=120000&serverSelectionTimeoutMS=120000"));
}

TEST(outdated_user_driver_ids_detects_only_present_incompatible_user_drivers)
{
    namespace fs = std::filesystem;
    fs::path empty_shipped = fresh_rel_dir("outdated_shipped");
    fs::path data = fresh_rel_dir("outdated_data");
    {
        EnvPairGuard env(L"DBPRO_DRIVERS_DIR", empty_shipped.wstring(), L"DBPRO_DATA_DIR", data.wstring());
        drivers::unload_all_for_tests(); // clear g_loaded cache from earlier driver tests

        // Empty user driver folder: nothing to update.
        CHECK(drivers::outdated_user_driver_ids().empty());

        // Fake mysql DLL in user dir, with recorded checksum matching the fake bytes -> fails LoadLibrary -> Incompatible.
        fs::create_directories(data / "drivers");
        std::string bytes = "MZ-not-a-real-driver-binary";
        {
            std::ofstream o(data / "drivers" / "dbpro_driver_mysql.dll", std::ios::binary | std::ios::trunc);
            o.write(bytes.data(), (std::streamsize)bytes.size());
        }
        std::string hex = drivers::sha256_hex(bytes);
        {
            std::ofstream o(data / "drivers" / "installed.json");
            o << "{\"files\":{\"dbpro_driver_mysql.dll\":\"" << hex << "\"}}";
        }
        auto ids = drivers::outdated_user_driver_ids();
        CHECK_EQ(ids.size(), size_t(1));
        CHECK_EQ(ids[0], std::string("mysql"));
        // postgres has no file at all (Missing, not Incompatible) -> not in list.
        CHECK(std::find(ids.begin(), ids.end(), std::string("postgres")) == ids.end());
        drivers::unload_all_for_tests();
    }
    std::error_code ec;
    fs::remove_all(empty_shipped, ec);
    fs::remove_all(data, ec);
}

TEST(diagnostics_report_filters_untrusted_lines_and_keeps_privacy_safe_events)
{
    std::string r = diagnostics::format_diagnostics_report(
        "0.3.0", 4,
        { "mysql Ready libmariadb", "evil\r\nSELECT * FROM secret_table password=hunter2" },
        "raw line with password=hunter2\n"
        "2026-12-31T10:00:00 caught-ui-exception site=b.on_save type=dbpDbError phase=idle\n"
        "raw SQL DROP TABLE users\n"
        "2026-12-31T10:00:01 event session-exit-clean\n");
    CHECK(r.find("version=0.3.0") != std::string::npos);
    CHECK(r.find("abi=4") != std::string::npos);
    CHECK(r.find("mysql Ready libmariadb") != std::string::npos);
    CHECK(r.find("site=b.on_save") != std::string::npos);
    CHECK(r.find("session-exit-clean") != std::string::npos);
    CHECK(r.find("hunter2") == std::string::npos);
    CHECK(r.find("password") == std::string::npos);
    CHECK(r.find("secret_table") == std::string::npos);
    CHECK(r.find("DROP TABLE") == std::string::npos);

    // End-to-end file read: poison lines written into crashes.log are filtered out by read_caught_log_tail.
    namespace fs = std::filesystem;
    fs::path dir = fs::temp_directory_path() / ("dbpro_repd_" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(dir, ec);
    wchar_t prev[1024] = {};
    DWORD prev_len = GetEnvironmentVariableW(L"DBPRO_DATA_DIR", prev, 1024);
    SetEnvironmentVariableW(L"DBPRO_DATA_DIR", dir.wstring().c_str());
    diagnostics::install_crash_handler();
    diagnostics::record_caught_exception("file-site", "class TestErr");
    {
        std::ofstream app(dir / "logs" / "crashes.log", std::ios::app);
        app << "2026-12-31T10:00:02 password=supersecret SQL SELECT * FROM t\n";
    }
    std::string tail = diagnostics::read_caught_log_tail(40);
    SetEnvironmentVariableW(L"DBPRO_DATA_DIR", prev_len ? prev : nullptr);
    diagnostics::install_crash_handler();
    CHECK(tail.find("site=file-site") != std::string::npos);
    CHECK(tail.find("supersecret") == std::string::npos);
    CHECK(tail.find("SELECT") == std::string::npos);
    fs::remove_all(dir, ec);
}
