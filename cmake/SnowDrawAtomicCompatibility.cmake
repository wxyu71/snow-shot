# https://github.com/mg-chao/snow-draw-engine/blob/306961c85117afc2fd0e00c5d408edee663085ea/crates/snow-draw-engine/src/session.rs#L106-L114
if(NOT DEFINED SNOW_DRAW_ENGINE_DIR)
    set(SNOW_DRAW_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/../snow-draw-engine")
endif()

set(_snow_session "${SNOW_DRAW_ENGINE_DIR}/crates/snow-draw-engine/src/session.rs")
file(READ "${_snow_session}" _snow_session_text)
string(REPLACE "\r\n" "\n" _snow_session_text "${_snow_session_text}")
string(SHA256 _snow_session_sha "${_snow_session_text}")
if(_snow_session_sha STREQUAL "c62e21252041c14ad3002bd2c8f237b9881b8fad3daaf4f5a61b9ce8364770e3")
    find_package(Git REQUIRED)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${SNOW_DRAW_ENGINE_DIR}" apply
            "${CMAKE_CURRENT_LIST_DIR}/../docs/patches/snow-draw-engine-atomic-api.patch"
        COMMAND_ERROR_IS_FATAL ANY)
    file(READ "${_snow_session}" _snow_session_text)
    string(REPLACE "\r\n" "\n" _snow_session_text "${_snow_session_text}")
    string(SHA256 _snow_session_sha "${_snow_session_text}")
    if(NOT _snow_session_sha STREQUAL "5952d8a14afe5ffdcdfd6af73a324ba023710e3023a2f1199b332adbbf533047")
        message(FATAL_ERROR "Drawing compatibility patch did not produce the expected session source")
    endif()
elseif(NOT _snow_session_sha STREQUAL "5952d8a14afe5ffdcdfd6af73a324ba023710e3023a2f1199b332adbbf533047"
       AND _snow_session_text MATCHES "\\.fetch_update\\(Ordering::Relaxed, Ordering::Relaxed, \\|used\\|")
    message(FATAL_ERROR "Drawing session source changed; review the upstream atomic API patch")
endif()
