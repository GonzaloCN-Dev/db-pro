#include "test.h"

#include "core/sqlgen.h"
#include "core/value_filter.h"

using namespace dbp;

static TableMeta int_table(const char *col)
{
    TableMeta m;
    m.table.name = "t";
    ColumnInfo c;
    c.name = col;
    c.cls = TypeClass::Integer;
    m.columns.push_back(c);
    return m;
}

TEST(value_filter_typed_in_null_and_empty_groups)
{
    TableMeta m = int_table("id");
    PageRequest req;

    auto one = make_value_filter("id", { Value::integer(5) });
    CHECK(!one.empty());
    req.filter = one;
    auto b = build_select(Dialect::Postgres, m, req, false);
    CHECK(b.sql.find("IN (") != std::string::npos);
    CHECK_EQ(b.params.size(), size_t(1));
    CHECK_EQ(b.params[0].i, int64_t(5));

    auto mixed = make_value_filter("id", { Value::null(), Value::integer(7) });
    req.filter = mixed;
    auto bm = build_select(Dialect::Postgres, m, req, false);
    CHECK(bm.sql.find("IN (") != std::string::npos);
    CHECK(bm.sql.find("IS NULL") != std::string::npos);
    CHECK_EQ(bm.params.size(), size_t(1));
    CHECK_EQ(bm.params[0].i, int64_t(7));

    auto only_null = make_value_filter("id", { Value::null() });
    req.filter = only_null;
    auto bn = build_select(Dialect::Postgres, m, req, false);
    CHECK(bn.sql.find("IS NULL") != std::string::npos);
    CHECK(bn.sql.find("IN (") == std::string::npos);
    CHECK_EQ(bn.params.size(), size_t(0));

    CHECK(make_value_filter("id", {}).empty());
}

TEST(value_filter_chunks_over_1000_values_without_sqlgen_error)
{
    TableMeta m = int_table("id");
    std::vector<Value> vals;
    for (int64_t i = 1; i <= 1204; ++i) vals.push_back(Value::integer(i));
    auto g = make_value_filter("id", vals);
    PageRequest req;
    req.filter = g;
    req.limit = 100;
    auto b = build_select(Dialect::Postgres, m, req, false); // must not throw max-1000 validation error
    CHECK_EQ(b.params.size(), size_t(1204));
}

TEST(initial_value_checks_and_choice_toggles_match_value_types)
{
    std::vector<Value> vals = { Value::integer(5), Value::integer(7), Value::null() };
    auto all = initial_value_checks(nullptr, vals);
    CHECK_EQ(all.size(), size_t(3));
    CHECK(all[0] && all[1] && all[2]);

    FilterGroup prev = make_value_filter("id", { Value::integer(5), Value::null() });
    auto sub = initial_value_checks(&prev, vals);
    CHECK(sub[0] && !sub[1] && sub[2]);

    CHECK(!same_value(Value::integer(5), Value::text("5")));
    CHECK(same_value(Value::null(), Value::null()));
    std::vector<Value> chosen;
    toggle_value_in_choices(chosen, Value::integer(5), true);
    toggle_value_in_choices(chosen, Value::integer(5), true);
    toggle_value_in_choices(chosen, Value::text("5"), true);
    CHECK_EQ(chosen.size(), size_t(2));
    toggle_value_in_choices(chosen, Value::integer(5), false);
    CHECK_EQ(chosen.size(), size_t(1));
    CHECK_EQ(chosen[0].kind, Value::Kind::Text);
}
