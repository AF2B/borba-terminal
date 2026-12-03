#include "borba/app/version.hpp"

#ifndef BORBA_TERMINAL_VERSION
#define BORBA_TERMINAL_VERSION "0.0.0"
#endif

namespace borba::app {

std::string_view version() noexcept {
    return BORBA_TERMINAL_VERSION;
}

} // namespace borba::app
