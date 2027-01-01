# Data-only AI files are independent of locally compiled routes. Verify each
# file against its reviewed digest before passing any bytes to the planner.
if(NOT WIN32)
    find_package(OpenSSL QUIET COMPONENTS Crypto)
endif()
function(ctr_enable_road_packs target)
    target_sources(${target} PRIVATE "${PROJECT_SOURCE_DIR}/platform/custom-tracks/native_road_pack.c")
    target_compile_definitions(${target} PRIVATE CTR_PACKED_ROADS=1)
    if(WIN32)
        target_link_libraries(${target} PRIVATE bcrypt)
    else()
        target_link_libraries(${target} PRIVATE OpenSSL::Crypto)
    endif()
endfunction()
if(WIN32 OR TARGET OpenSSL::Crypto)
    ctr_enable_road_packs(crash_team_racing_expanded)
else()
    message(STATUS "No digest provider. Using local AI recipes and built-in track paths.")
endif()

# Route tables contain information from the owner's game. Keep every output
# in the binary tree and use the same files for the game and its track tests.
set(CTR_GAME_DATA "" CACHE FILEPATH "Path to an original NTSC-U data track or BIGFILE.BIG")
set(CTR_CUSTOM_TRACKS "" CACHE PATH "Optional installed circuits to compile reviewed AI networks for")
option(CTR_INDEX_INSTALLED_TRACKS "Compile supported tracks from assets/tracks in addition to optional pack files" OFF)
set(_ctr_input "${CTR_GAME_DATA}")
if(NOT _ctr_input)
    foreach(file IN ITEMS ctr-u.bin BIGFILE.BIG)
        if(EXISTS "${PROJECT_SOURCE_DIR}/assets/${file}")
            set(_ctr_input "${PROJECT_SOURCE_DIR}/assets/${file}")
            break()
        endif()
    endforeach()
endif()

set(CTR_HAS_RETAIL_AI OFF)
if(NOT _ctr_input)
    message(STATUS "No local game data. Using track navigation only. Supply CTR_GAME_DATA and reconfigure for learned routes and their integration tests.")
    return()
endif()
if(NOT EXISTS "${_ctr_input}" OR IS_DIRECTORY "${_ctr_input}")
    message(FATAL_ERROR "CTR_GAME_DATA must point to a local game image or BIGFILE.BIG.")
endif()

find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
set(CTR_HAS_RETAIL_AI ON)
set(_ctr_tools "${PROJECT_SOURCE_DIR}/scripts/roads")
set(_ctr_output "${PROJECT_BINARY_DIR}/generated/unlimited-roads")
file(GLOB_RECURSE _ctr_recipes CONFIGURE_DEPENDS "${_ctr_tools}/*.py" "${_ctr_tools}/*.json")
file(MAKE_DIRECTORY "${_ctr_output}")
# Treat a changed input path as a rebuild even if the replacement is older.
file(CONFIGURE OUTPUT "${_ctr_output}/source.txt" CONTENT "@_ctr_input@\n" @ONLY)
set(_ctr_inputs "${_ctr_output}/source.txt" ${_ctr_recipes} "${PROJECT_SOURCE_DIR}/game/zGlobal_DATA.c"
                "${PROJECT_SOURCE_DIR}/include/namespace_Level.h")
add_custom_command(
    OUTPUT "${_ctr_output}/catalog.inc"
    COMMAND "${Python3_EXECUTABLE}" -B "${_ctr_tools}/prepare.py" "${_ctr_input}" "${_ctr_output}"
    DEPENDS "${_ctr_input}" ${_ctr_inputs}
    COMMENT "Preparing the 18 original AI networks from local game data"
    VERBATIM
)
set(_ctr_tracks "${CTR_CUSTOM_TRACKS}")
if(_ctr_tracks)
    if(NOT IS_DIRECTORY "${_ctr_tracks}")
        message(FATAL_ERROR "CTR_CUSTOM_TRACKS must point to a directory of installed track folders.")
    endif()
elseif(CTR_INDEX_INSTALLED_TRACKS)
    set(_ctr_tracks "${PROJECT_SOURCE_DIR}/assets/tracks")
else()
    # Always generate a fresh empty index when optional tracks are disabled.
    set(_ctr_tracks "${_ctr_output}/no-custom-tracks")
endif()
file(GLOB _ctr_circuits CONFIGURE_DEPENDS "${_ctr_tracks}/*/track.lev" "${_ctr_tracks}/*/track.ini")
# Deleting a package removes a dependency. A separate list stamp ensures this
# also invalidates custom.inc without regenerating all eighteen retail tracks.
file(CONFIGURE OUTPUT "${_ctr_output}/tracks.txt" CONTENT "@_ctr_tracks@\n@_ctr_circuits@\n" @ONLY)
add_custom_command(
    OUTPUT "${_ctr_output}/custom.inc"
    COMMAND "${Python3_EXECUTABLE}" -B "${_ctr_tools}/build_custom_roads.py" "${_ctr_tracks}" "${_ctr_output}"
    DEPENDS ${_ctr_inputs} ${_ctr_circuits} "${_ctr_output}/tracks.txt"
    COMMENT "Indexing optional AI routes"
    VERBATIM
)
add_custom_target(ctr_local_roads DEPENDS "${_ctr_output}/catalog.inc" "${_ctr_output}/custom.inc")
function(ctr_use_local_roads target)
    add_dependencies(${target} ctr_local_roads)
    target_include_directories(${target} PRIVATE "${PROJECT_BINARY_DIR}/generated")
    target_compile_definitions(${target} PRIVATE CTR_LOCAL_ROADS=1)
endfunction()
ctr_use_local_roads(crash_team_racing_expanded)

# Authors can build the data-only export utility on demand. The optional
# override accepts trusted, locally generated C headers for a separate batch.
set(CTR_ROAD_EXPORT_HEADERS "" CACHE PATH "Trusted generated headers for the offline pack authoring target")
add_executable(ctr_pack_roads EXCLUDE_FROM_ALL tools/PackRoads.c)
set_target_properties(ctr_pack_roads PROPERTIES C_STANDARD 17 C_STANDARD_REQUIRED ON C_EXTENSIONS OFF)
target_compile_definitions(ctr_pack_roads PRIVATE CTR_INTERNAL _CRT_SECURE_NO_WARNINGS)
target_include_directories(ctr_pack_roads PRIVATE "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}")
if(CTR_ROAD_EXPORT_HEADERS)
    target_include_directories(ctr_pack_roads PRIVATE "${CTR_ROAD_EXPORT_HEADERS}")
else()
    target_include_directories(ctr_pack_roads PRIVATE "${_ctr_output}")
    add_dependencies(ctr_pack_roads ctr_local_roads)
endif()
