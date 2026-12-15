# Patch script run by FetchContent's PATCH_COMMAND for raylib; the working
# directory is the fetched raylib source tree.
#
# raylib 5.5 declares cmake_minimum_required(VERSION 3.5), and CMake >= 3.31
# emits a deprecation warning for any declared minimum below 3.10. Bump the
# declared minimum to 3.10 so dependency builds stay warning-free on both old
# and new CMake. Only the six policies introduced between 3.5 and 3.10
# (CMP0066..CMP0071: try_compile signatures, macOS RPATH/install_name, IPO,
# file(GENERATE) relative paths, AUTOMOC) switch to NEW defaults -- none of
# which raylib relies on.
#
# Idempotent, and a no-op if the declared minimum is already >= 3.10 or the
# expected line is missing.

file(READ "CMakeLists.txt" raylib_cml)
if(raylib_cml MATCHES "cmake_minimum_required\\(VERSION ([0-9]+)\\.([0-9]+)")
    set(raylib_min_maj "${CMAKE_MATCH_1}")
    set(raylib_min_min "${CMAKE_MATCH_2}")
    if(raylib_min_maj LESS 3 OR (raylib_min_maj EQUAL 3 AND raylib_min_min LESS 10))
        string(REGEX REPLACE
            "cmake_minimum_required\\(VERSION ${raylib_min_maj}\\.${raylib_min_min}[^)]*\\)"
            "cmake_minimum_required(VERSION 3.10)"
            raylib_cml "${raylib_cml}")
        file(WRITE "CMakeLists.txt" "${raylib_cml}")
        message(STATUS "raylib: bumped cmake_minimum_required "
                       "${raylib_min_maj}.${raylib_min_min} -> 3.10 "
                       "(keeps CMake >= 3.31 from warning about < 3.10)")
    endif()
endif()
