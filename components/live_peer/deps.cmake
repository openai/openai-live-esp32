# Find the sources from tools/prepare_peer.py. The board preparation scripts put
# them next to the private directory; LIVE_PEER_DEPS_DIR overrides that location.
set(LIVE_PEER_DEPS "$ENV{LIVE_PEER_DEPS_DIR}")
if(NOT LIVE_PEER_DEPS AND DEFINED ENV{LIVE_VOICE_PRIVATE_DIR})
    get_filename_component(LIVE_PEER_DEPS "$ENV{LIVE_VOICE_PRIVATE_DIR}/../vendor/peer" ABSOLUTE)
endif()
if(NOT EXISTS "${LIVE_PEER_DEPS}/usrsctp/usrsctplib/usrsctp.h")
    message(FATAL_ERROR "No peer dependencies in '${LIVE_PEER_DEPS}'. Run the preparation "
        "script for your board, then set LIVE_VOICE_PRIVATE_DIR to the private directory it prints. "
        "LIVE_PEER_DEPS_DIR overrides this location, so correct or unset it if it is set.")
endif()
