# BORBA_SANITIZER selects the checking runtime: none, address (ASan + UBSan) or thread (TSan).
set(BORBA_SANITIZER "none" CACHE STRING "Sanitizer: none, address or thread")
set_property(CACHE BORBA_SANITIZER PROPERTY STRINGS none address thread)

add_library(borba_sanitizers INTERFACE)

if(BORBA_SANITIZER STREQUAL "address")
    target_compile_options(borba_sanitizers INTERFACE
        -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    target_link_options(borba_sanitizers INTERFACE -fsanitize=address,undefined)
elseif(BORBA_SANITIZER STREQUAL "thread")
    target_compile_options(borba_sanitizers INTERFACE -fsanitize=thread -fno-omit-frame-pointer)
    target_link_options(borba_sanitizers INTERFACE -fsanitize=thread)
elseif(NOT BORBA_SANITIZER STREQUAL "none")
    message(FATAL_ERROR "BORBA_SANITIZER must be none, address or thread")
endif()
