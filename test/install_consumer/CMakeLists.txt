# Built by the install_consumer test against an installed FrameLink only:
# find_package(framelink), the public headers and the installed libraries.
cmake_minimum_required(VERSION 3.20)
project(framelink_install_consumer LANGUAGES C CXX)
find_package(framelink 1.0 CONFIG REQUIRED)

add_executable(fl_consumer_core consumer_core.c)
set_target_properties(fl_consumer_core PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
target_link_libraries(fl_consumer_core PRIVATE framelink::framelink)

if(framelink_HAS_GST_SESSION)
    add_executable(fl_consumer_session consumer_session.c)
    set_target_properties(fl_consumer_session PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(fl_consumer_session PRIVATE framelink::gst_session)
endif()
