# Shared warning + hardening flags for every project target (roadmap item 10).
#
# Call tetris_target_flags(<target>) once per target the project builds; the
# same set applies everywhere (game and all test binaries):
#
#   warnings:  /W4 or -Wall -Wextra -Wpedantic -Wshadow, plus -Werror//WX
#              when TETRIS_WERROR is on (CI's warning-regression guard).
#              -Wshadow mirrors MSVC C4457 (a local hiding a parameter), the
#              warning class that broke the Windows build once already.
#   hardening: FORTIFY_SOURCE + stack protector (GNU/Clang, warning-free even
#              at -O0 so Debug/sanitizer builds keep them); full RELRO on
#              Linux; /guard:cf on MSVC. docs/SECURITY.md S3.
#   MSVC CRT:  our code deliberately uses the classic API (getenv/fopen for
#              read-only config access); C4996 "may be unsafe" is noise that
#              would fail /WX builds. raylib builds clean with its own flags.
#
# Dependency (raylib) flags stay separate: it is fetched with its own settings
# and only needs the benign-warning silencing in the top-level CMakeLists.
function(tetris_target_flags tgt)
    if (MSVC)
        target_compile_options(${tgt} PRIVATE /W4)
        if (TETRIS_WERROR)
            target_compile_options(${tgt} PRIVATE /WX)
        endif()
        target_compile_options(${tgt} PRIVATE /guard:cf)
        target_link_options(${tgt} PRIVATE /guard:cf)
        target_compile_definitions(${tgt} PRIVATE _CRT_SECURE_NO_WARNINGS)
    else()
        target_compile_options(${tgt} PRIVATE -Wall -Wextra -Wpedantic -Wshadow)
        if (TETRIS_WERROR)
            target_compile_options(${tgt} PRIVATE -Werror)
        endif()
        if (CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
            target_compile_options(${tgt} PRIVATE
                -D_FORTIFY_SOURCE=2 -fstack-protector-strong)
            if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
                target_link_options(${tgt} PRIVATE -Wl,-z,relro -Wl,-z,now)
            endif()
        endif()
    endif()
endfunction()