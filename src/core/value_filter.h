#pragma once

#include <vector>

#include "core.h"

namespace dbp {

// Builds a typed FilterGroup (In chunks of <=1000 plus optional IsNull OR-ed together) for the chosen values.
// NULL values use Op::IsNull so no NULL literal is ever bound into an IN list.
FilterGroup make_value_filter(const std::string &column, const std::vector<Value> &chosen_vals);

// Initial checkbox states for values listed in the dialog: all true when no previous filter exists.
std::vector<bool> initial_value_checks(const FilterGroup *prev_for_column, const std::vector<Value> &vals);

// All values selected by a previous value filter group (all In values plus NULL if IsNull present), without page cap.
std::vector<Value> chosen_values_from_group(const FilterGroup *prev_for_column);

bool same_value(const Value &a, const Value &b); // exact Value kind and typed payload (never display-string compare)
void toggle_value_in_choices(std::vector<Value> &chosen, const Value &v, bool add);

} // namespace dbp
