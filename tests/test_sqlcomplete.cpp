#include "test.h"

#include "core/sqlcomplete.h"
#include "core/sqlgen.h"

using namespace dbp;

TEST(completion_token_extracts_last_identifier_word)
{
    CHECK_EQ(completion_token("SELECT * FROM public.us"), std::string("us"));
    CHECK_EQ(completion_token("SELECT  "), std::string(""));
    CHECK_EQ(completion_token("WHERE pa"), std::string("pa"));
    CHECK_EQ(completion_token("WHERE país"), std::string("país"));
    CHECK_EQ(completion_token(""), std::string(""));
}

TEST(sql_completions_quotes_identifiers_and_ranks_prefix_first)
{
    auto items = sql_completions({ "orders", "customer orders" }, { "id", "select", "sub_id" }, "ord", Dialect::Postgres);
    CHECK(!items.empty());
    CHECK_EQ(items[0].label, std::string("orders"));
    CHECK_EQ(items[0].insert_text, std::string("orders"));

    // Substring order: "ord" prefix matches orders score 0; also test prefix-before-substring explicitly:
    auto by_id = sql_completions({}, { "sub_id", "id" }, "id", Dialect::Postgres);
    CHECK(by_id.size() >= 2);
    CHECK_EQ(by_id[0].label, std::string("id"));

    bool found_cust_quoted = false, found_kw = false, found_kw_col = false;
    auto all = sql_completions({ "orders", "customer orders" }, { "id", "select" }, "", Dialect::Postgres);
    for (const auto &it : all) {
        if (it.label == "customer orders" && it.kind == "table" && it.insert_text == quote_ident(Dialect::Postgres, "customer orders")) found_cust_quoted = true;
        if (it.kind == "keyword" && it.label == "SELECT" && it.insert_text == "SELECT") found_kw = true;
        if (it.label == "select" && it.kind == "column" && it.insert_text == quote_ident(Dialect::Postgres, "select")) found_kw_col = true;
    }
    CHECK(found_cust_quoted);
    CHECK(found_kw);
    CHECK(found_kw_col);

    auto my_kw = sql_completions({}, { "select" }, "sel", Dialect::MySql);
    bool my_quoted = false;
    for (const auto &it : my_kw) if (it.kind == "column" && it.label == "select" && it.insert_text == quote_ident(Dialect::MySql, "select")) my_quoted = true;
    CHECK(my_quoted);
}

TEST(sql_completions_functions_limit_and_nosql_mode)
{
    auto f = sql_completions({}, {}, "cou", Dialect::Sqlite);
    bool has_count = false;
    for (const auto &it : f) if (it.label == "COUNT" && it.insert_text == "COUNT(" && it.kind == "function") has_count = true;
    CHECK(has_count);

    auto limited = sql_completions({}, {}, "", Dialect::Sqlite, true, 5);
    CHECK(limited.size() <= 5);

    auto nosql = sql_completions({ "users" }, { "name" }, "", Dialect::Sqlite, false);
    CHECK(!nosql.empty());
    for (const auto &it : nosql) CHECK(it.kind == "table" || it.kind == "column");

    auto mongo_fn = sql_completions({}, {}, "cou", Dialect::Sqlite, false);
    CHECK(mongo_fn.empty());
}

TEST(sql_completions_skips_empty_and_invalid_names_without_throwing)
{
    auto items = sql_completions({ "", std::string(300, 'x'), "ok_table", std::string("bad\0name", 8) },
                                 { "", "ok_col" }, "", Dialect::Postgres);
    CHECK(!items.empty());
    bool has_ok_table = false, has_ok_col = false;
    for (const auto &it : items) {
        CHECK(!it.label.empty());
        if (it.label == "ok_table") has_ok_table = true;
        if (it.label == "ok_col") has_ok_col = true;
    }
    CHECK(has_ok_table);
    CHECK(has_ok_col);
}

TEST(sql_completions_quotes_literal_keywords_and_parenless_current_timestamp)
{
    auto items = sql_completions({}, { "true", "false", "cast", "convert" }, "", Dialect::Postgres);
    int quoted = 0;
    for (const auto &it : items) {
        if (it.kind != "column") continue;
        if (it.insert_text == quote_ident(Dialect::Postgres, it.label)) ++quoted;
    }
    CHECK_EQ(quoted, 4);

    auto ct = sql_completions({}, {}, "current_", Dialect::Postgres);
    bool bare_ct = false;
    for (const auto &it : ct) if (it.label == "CURRENT_TIMESTAMP" && it.insert_text == "CURRENT_TIMESTAMP") bare_ct = true;
    CHECK(bare_ct);
}
