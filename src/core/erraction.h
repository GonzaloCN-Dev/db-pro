#pragma once

#include "core.h"

namespace dbp {
enum class ErrContext { Connect, PageLoad, Save, Sql };
enum class ErrAction { None, Reconnect, RetryLoad, IncreaseTimeout, ReloadAfterConflict };

struct ErrAdvice {
    const char *hint_key = "err.hint.other";
    ErrAction action = ErrAction::None;
    const char *action_label_key = "";
};

// Maps a DbError kind and UI context to a safe, non-destructive follow-up action.
ErrAdvice err_advice(ErrKind kind, ErrContext ctx);

} // namespace dbp
