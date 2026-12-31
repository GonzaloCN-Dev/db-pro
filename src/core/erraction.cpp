#include "erraction.h"

#include "core.h"

namespace dbp {

ErrAdvice err_advice(ErrKind kind, ErrContext ctx)
{
    switch (kind) {
    case ErrKind::Connection:
        return { "err.hint.connection", ErrAction::Reconnect, "err.act.reconnect" };
    case ErrKind::Timeout:
        if (ctx == ErrContext::Connect) return { "err.hint.conn-timeout", ErrAction::Reconnect, "err.act.retry-connect" };
        return { "err.hint.timeout", ErrAction::IncreaseTimeout, "err.act.settings-timeout" };
    case ErrKind::Conflict:
        if (ctx == ErrContext::Save) return { "err.hint.conflict", ErrAction::ReloadAfterConflict, "err.act.reload-discard" };
        return { "err.hint.conflict", ErrAction::None, "" };
    case ErrKind::Query:
        if (ctx == ErrContext::PageLoad) return { "err.hint.query", ErrAction::RetryLoad, "err.act.retry" };
        return { "err.hint.query", ErrAction::None, "" };
    case ErrKind::Validation: return { "err.hint.validation", ErrAction::None, "" };
    case ErrKind::ReadOnly: return { "err.hint.readonly", ErrAction::None, "" };
    case ErrKind::Unsupported: return { "err.hint.unsupported", ErrAction::None, "" };
    case ErrKind::Cancelled: return { "err.hint.cancelled", ErrAction::None, "" };
    case ErrKind::Other: break;
    }
    return { "err.hint.other", ErrAction::None, "" };
}

} // namespace dbp
