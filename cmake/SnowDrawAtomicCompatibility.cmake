# https://github.com/mg-chao/snow-draw-engine/blob/87a9755d67531296b15ae25688f2ece7da4b2440/crates/snow-draw-engine/src/session.rs#L106-L114
if(NOT DEFINED SNOW_DRAW_ENGINE_DIR)
    set(SNOW_DRAW_ENGINE_DIR "${CMAKE_CURRENT_LIST_DIR}/../snow-draw-engine")
endif()

set(_snow_session "${SNOW_DRAW_ENGINE_DIR}/crates/snow-draw-engine/src/session.rs")
file(READ "${_snow_session}" _snow_session_text)
string(REPLACE "\r\n" "\n" _snow_session_text "${_snow_session_text}")
string(SHA256 _snow_session_sha "${_snow_session_text}")
if(_snow_session_sha STREQUAL "dd734e92b84e011c86f08f378c378487657f3e3fc44ae767ef46c6f7255968d4")
    find_package(Git REQUIRED)
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" -C "${SNOW_DRAW_ENGINE_DIR}" apply
            "${CMAKE_CURRENT_LIST_DIR}/../docs/patches/snow-draw-engine-atomic-api.patch"
        COMMAND_ERROR_IS_FATAL ANY)
    file(READ "${_snow_session}" _snow_session_text)
    string(REPLACE "\r\n" "\n" _snow_session_text "${_snow_session_text}")
    string(SHA256 _snow_session_sha "${_snow_session_text}")
    if(NOT _snow_session_sha STREQUAL "a6ebdebed78b1aa4894f6f136aef96cf2a64dae1c3a684837fbb96a9d49d1f59")
        message(FATAL_ERROR "Drawing compatibility patch did not produce the expected session source")
    endif()
elseif(NOT _snow_session_sha STREQUAL "a6ebdebed78b1aa4894f6f136aef96cf2a64dae1c3a684837fbb96a9d49d1f59"
       AND _snow_session_text MATCHES "\\.fetch_update\\(Ordering::Relaxed, Ordering::Relaxed, \\|used\\|")
    message(FATAL_ERROR "Drawing session source changed; review the upstream atomic API patch")
endif()
