#include "test.h"

#include "core/erraction.h"
#include "release_notes.h"

using namespace dbp;

TEST(err_advice_maps_kinds_and_contexts_to_safe_actions)
{
    auto c = err_advice(ErrKind::Connection, ErrContext::Connect);
    CHECK(c.action == ErrAction::Reconnect);
    CHECK(std::string(c.hint_key) == "err.hint.connection");
    CHECK(c.action_label_key == "err.act.reconnect");

    auto t = err_advice(ErrKind::Timeout, ErrContext::Sql);
    CHECK(t.action == ErrAction::IncreaseTimeout);
    CHECK(t.action_label_key[0] != '\0');

    auto cf = err_advice(ErrKind::Conflict, ErrContext::Save);
    CHECK(cf.action == ErrAction::ReloadAfterConflict);

    auto q = err_advice(ErrKind::Query, ErrContext::PageLoad);
    CHECK(q.action == ErrAction::RetryLoad);

    CHECK(err_advice(ErrKind::Query, ErrContext::Save).action == ErrAction::None);
    CHECK(err_advice(ErrKind::Query, ErrContext::Sql).action == ErrAction::None);
    CHECK(err_advice(ErrKind::Cancelled, ErrContext::PageLoad).action == ErrAction::None);
    CHECK(err_advice(ErrKind::ReadOnly, ErrContext::Save).action == ErrAction::None);
    CHECK(err_advice(ErrKind::Validation, ErrContext::Save).hint_key[0] != '\0');
    // A connection timeout offers retrying the connection (not query-timeout settings, which don't apply).
    CHECK(err_advice(ErrKind::Timeout, ErrContext::Connect).action == ErrAction::Reconnect);
}

TEST(extract_version_notes_finds_section_between_headers_and_rules)
{
    std::string text = "# Db Pro 0.4.0\r\n\r\n- Newer thing\r\n\r\n---\r\n# Db Pro 0.3.0\r\n\r\n## Qué corrige\r\n\r\n- **Fixed A**\r\n- Fixed B\r\n\r\n---\r\n# Db Pro 0.2.9\r\nold stuff\r\n";
    std::string n = extract_version_notes(text, "0.3.0");
    CHECK(n.find("Db Pro 0.3.0") != std::string::npos);
    CHECK(n.find("Fixed A") != std::string::npos);
    CHECK(n.find("Fixed B") != std::string::npos);
    CHECK(n.find("**") == std::string::npos);
    CHECK(n.find("##") == std::string::npos);
    CHECK(n.find("Newer thing") == std::string::npos);
    CHECK(n.find("old stuff") == std::string::npos);
    CHECK(extract_version_notes(text, "9.9.9").empty());
}
