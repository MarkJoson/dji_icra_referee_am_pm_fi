# Sanitizer support for host builds

option(RM_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

if(RM_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
    message(STATUS "Sanitizers enabled: ASan + UBSan")
endif()
