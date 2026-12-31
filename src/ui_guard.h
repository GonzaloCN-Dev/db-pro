// Guards C++ functors called from Slint's Rust trampolines (Callback::set_handler, Timer, invoke_from_event_loop).
// Slint 1.19 invokes C++ thunks from `extern "C"` functions WITHOUT a try/catch: an escaping C++ exception unwinds
// into Rust, which aborts the process immediately (no dialog, no SetUnhandledExceptionFilter, no terminate handler).
// Wrapping at the boundary turns that into a logged, non-fatal caught-ui-exception record.
#pragma once

#include <functional>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <utility>

#include "diagnostics.h"

namespace dbp {

template <class F>
auto slint_safe(std::string site, F f)
{
    return [site = std::move(site), f = std::move(f)](auto &&...args) mutable -> decltype(auto) {
        using R = std::invoke_result_t<F &, decltype(args)...>;
        try {
            if constexpr (std::is_void_v<R>) {
                std::invoke(f, std::forward<decltype(args)>(args)...);
                return;
            } else {
                return std::invoke(f, std::forward<decltype(args)>(args)...);
            }
        } catch (const std::exception &e) {
            // Never log e.what(): it can contain server names, queries or driver text. typeid is compile-time static.
            diagnostics::record_caught_exception(site, typeid(e).name());
            if constexpr (!std::is_void_v<R>) return R {};
        } catch (...) {
            diagnostics::record_caught_exception(site, "non-std");
            if constexpr (!std::is_void_v<R>) return R {};
        }
    };
}

} // namespace dbp
