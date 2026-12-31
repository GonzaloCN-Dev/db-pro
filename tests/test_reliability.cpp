#include "test.h"

#include <filesystem>
#include <fstream>
#include <string>

#include <windows.h>

#include "store.h"
#include "core/core.h"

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
