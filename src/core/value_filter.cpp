#include "value_filter.h"

#include <algorithm>

namespace dbp {

namespace {

void collect_in_values(const FilterGroup &g, std::vector<Value> &in_vals, bool &has_null_op)
{
    for (const auto &c : g.conds) {
        if (c.op == Op::In || c.op == Op::NotIn)
            for (const auto &v : c.values) {
                if (v.kind == Value::Kind::Null) has_null_op = true;
                in_vals.push_back(v);
            }
        else if (c.op == Op::IsNull) has_null_op = true;
    }
    for (const auto &sub : g.groups) collect_in_values(sub, in_vals, has_null_op);
}

} // namespace

bool same_value(const Value &a, const Value &b)
{
    if (a.kind != b.kind) return false;
    switch (a.kind) {
    case Value::Kind::Null:
    case Value::Kind::Missing:
    case Value::Kind::Default: return true;
    case Value::Kind::Bool:
    case Value::Kind::Int: return a.i == b.i;
    case Value::Kind::Float: return a.d == b.d;
    default: return a.s == b.s;
    }
}

void toggle_value_in_choices(std::vector<Value> &chosen, const Value &v, bool add)
{
    for (size_t i = 0; i < chosen.size(); ++i) {
        if (same_value(chosen[i], v)) {
            if (!add) chosen.erase(chosen.begin() + i);
            return;
        }
    }
    if (add) chosen.push_back(v);
}

FilterGroup make_value_filter(const std::string &column, const std::vector<Value> &chosen_vals)
{
    std::vector<Value> non_nulls;
    bool has_null = false;
    for (const auto &v : chosen_vals) {
        if (v.kind == Value::Kind::Null) has_null = true;
        else toggle_value_in_choices(non_nulls, v, true); // deduplicates identical chosen values
    }

    std::vector<FilterGroup> alts;
    for (size_t start = 0; start < non_nulls.size(); start += 1000) {
        size_t end = std::min(non_nulls.size(), start + 1000);
        FilterGroup g;
        Condition c;
        c.column = column;
        c.op = Op::In;
        c.values.assign(non_nulls.begin() + (ptrdiff_t)start, non_nulls.begin() + (ptrdiff_t)end);
        g.conds.push_back(std::move(c));
        alts.push_back(std::move(g));
    }
    if (has_null) {
        FilterGroup ng;
        Condition nc;
        nc.column = column;
        nc.op = Op::IsNull;
        ng.conds.push_back(std::move(nc));
        alts.push_back(std::move(ng));
    }

    if (alts.empty()) return {};
    if (alts.size() == 1) return alts[0];
    FilterGroup out;
    out.logic = Logic::Or;
    out.groups = std::move(alts);
    return out;
}

std::vector<Value> chosen_values_from_group(const FilterGroup *prev_for_column)
{
    std::vector<Value> out;
    if (!prev_for_column) return out;
    std::vector<Value> in_vals;
    bool has_null = false;
    collect_in_values(*prev_for_column, in_vals, has_null);
    for (const auto &v : in_vals) if (v.kind != Value::Kind::Null) toggle_value_in_choices(out, v, true);
    if (has_null) toggle_value_in_choices(out, Value::null(), true);
    return out;
}

std::vector<bool> initial_value_checks(const FilterGroup *prev_for_column, const std::vector<Value> &vals)
{
    std::vector<bool> out(vals.size(), true);
    if (!prev_for_column) return out;
    std::vector<Value> in_vals;
    bool has_null = false;
    collect_in_values(*prev_for_column, in_vals, has_null);
    for (size_t i = 0; i < vals.size(); ++i) {
        bool found = vals[i].kind == Value::Kind::Null ? has_null : false;
        for (const auto &v : in_vals) if (same_value(v, vals[i])) { found = true; break; }
        out[i] = found;
    }
    return out;
}

} // namespace dbp
