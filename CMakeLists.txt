cmake_minimum_required(VERSION 3.20)
project(framelink LANGUAGES CXX VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(FRAMELINK_BUILD_TESTS "Build the framelink self-tests" ON)
option(FRAMELINK_BUILD_GST "Build the GStreamer elements when GStreamer is found" ON)

if(WIN32)
    add_library(framelink SHARED
        src/framelink_win.cpp
        src/framelink_slots.cpp
        src/fl_ipc_win32.cpp)
    target_link_libraries(framelink PRIVATE d3d11 dxgi)
    target_compile_definitions(framelink PRIVATE _CRT_SECURE_NO_WARNINGS)
    # Set here, before the shared headers are appended below (it used to be set
    # after them and dropped framelink_shared_cpu_channel.h and
    # framelink_shared_cpu_win.h from the Windows install).
    set_target_properties(framelink PROPERTIES
        PUBLIC_HEADER "include/framelink.h;include/framelink_d3d11.h;include/framelink_slots.h;include/framelink_trace.hpp;include/framelink_sync_fd.h")
elseif(UNIX AND NOT ANDROID)
    find_package(PkgConfig REQUIRED)
    # GBM allocates the ring and exports dma-buf fds; libdrm supplies the
    # DRM_FORMAT_* codes. Both are Mesa-side, no GPU vendor SDK involved.
    pkg_check_modules(GBM REQUIRED IMPORTED_TARGET gbm)
    pkg_check_modules(DRM REQUIRED IMPORTED_TARGET libdrm)
    add_library(framelink SHARED
        src/framelink_linux.cpp
        src/framelink_slots.cpp
        src/fl_ipc_posix.cpp)
    target_link_libraries(framelink PRIVATE PkgConfig::GBM PkgConfig::DRM pthread)
    set_target_properties(framelink PROPERTIES
        PUBLIC_HEADER "include/framelink.h;include/framelink_dmabuf.h;include/framelink_slots.h;include/framelink_trace.hpp;include/framelink_sync_fd.h")
elseif(ANDROID)
    # Static: APK native modules embed it, and there is no system loader story
    # for a bare shared library on Android anyway.
    add_library(framelink STATIC
        src/framelink_android.cpp
        src/framelink_slots.cpp
        src/fl_ipc_posix.cpp)
    target_link_libraries(framelink PRIVATE android log)
    set_target_properties(framelink PROPERTIES
        PUBLIC_HEADER "include/framelink.h;include/framelink_ahb.h;include/framelink_slots.h;include/framelink_trace.hpp;include/framelink_sync_fd.h")
else()
    message(FATAL_ERROR "framelink has no backend for this platform yet")
endif()

target_sources(framelink PRIVATE src/fl_trace.cpp src/framelink_session.cpp src/framelink_memory.cpp src/framelink_shared_cpu.cpp)
target_sources(framelink PRIVATE src/framelink_shared_cpu_channel.cpp)
set_property(TARGET framelink APPEND PROPERTY PUBLIC_HEADER include/framelink_shared_cpu_channel.h)
if(WIN32)
    set_property(TARGET framelink APPEND PROPERTY PUBLIC_HEADER include/framelink_shared_cpu_win.h)
endif()
option(FRAMELINK_DISABLE_TRACE "Compile out all tracing" OFF)
if(FRAMELINK_DISABLE_TRACE)
    add_compile_definitions(FL_TRACE_COMPILED_OUT)
endif()

target_include_directories(framelink
    PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
            $<INSTALL_INTERFACE:include>
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
set_target_properties(framelink PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR})

set_property(TARGET framelink APPEND PROPERTY PUBLIC_HEADER include/framelink_session.h include/framelink_memory.h include/framelink_shared_cpu.h)
# Header-only Vulkan interop: inline wrappers over the platform headers. The
# library itself never links or includes Vulkan.
set_property(TARGET framelink APPEND PROPERTY PUBLIC_HEADER include/framelink_vulkan.h)

if(FRAMELINK_BUILD_TESTS)
    # Two processes, because that is the only way to test what this library
    # does. fl_consume owns the ring and verifies pixels; fl_produce attaches
    # and draws.
    enable_testing()
    if(ANDROID)
        add_executable(fl_read_lease_egl test/fl_read_lease_egl.cpp)
        target_link_libraries(fl_read_lease_egl PRIVATE framelink EGL GLESv2)
    elseif(UNIX)
        pkg_check_modules(LEASE_EGL QUIET IMPORTED_TARGET egl glesv2)
        if(LEASE_EGL_FOUND)
            add_executable(fl_read_lease_egl test/fl_read_lease_egl.cpp)
            target_link_libraries(fl_read_lease_egl PRIVATE framelink PkgConfig::LEASE_EGL)
        endif()
    endif()
    if(UNIX AND NOT ANDROID AND TARGET PkgConfig::LEASE_EGL)
        add_executable(fl_egl_readback test/fl_egl_readback.cpp)
        target_link_libraries(fl_egl_readback PRIVATE framelink PkgConfig::LEASE_EGL PkgConfig::GBM PkgConfig::DRM pthread)
        add_test(NAME egl_readback COMMAND fl_egl_readback)
        set_tests_properties(egl_readback PROPERTIES TIMEOUT 60)
    endif()
    if(TARGET fl_read_lease_egl)
        add_executable(fl_native_cpu_write_visibility test/fl_native_cpu_write_visibility.cpp)
        if(ANDROID)
            target_link_libraries(fl_native_cpu_write_visibility PRIVATE framelink EGL GLESv2)
        else()
            target_link_libraries(fl_native_cpu_write_visibility PRIVATE framelink PkgConfig::LEASE_EGL)
        endif()
        add_test(NAME native_cpu_write_visibility COMMAND fl_native_cpu_write_visibility)
        set_tests_properties(native_cpu_write_visibility PROPERTIES TIMEOUT 60)
        add_test(NAME read_lease_egl COMMAND fl_read_lease_egl)
        add_test(NAME read_lease_egl_producer_death COMMAND fl_read_lease_egl --producer-death)
        add_test(NAME read_lease_egl_delayed_completion COMMAND fl_read_lease_egl --delayed-completion)
        add_test(NAME read_lease_egl_gpu_busy_completion COMMAND fl_read_lease_egl --gpu-busy-completion)
        set_tests_properties(read_lease_egl read_lease_egl_producer_death read_lease_egl_delayed_completion read_lease_egl_gpu_busy_completion PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
        # It saturates the GPU for about 0.7 s: never alongside timing-sensitive GPU tests.
        set_tests_properties(read_lease_egl_gpu_busy_completion PROPERTIES RUN_SERIAL TRUE)
    endif()
    add_executable(fl_read_leases test/fl_read_leases.cpp)
    target_link_libraries(fl_read_leases PRIVATE framelink)
    add_test(NAME read_leases COMMAND fl_read_leases)
    set_tests_properties(read_leases PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
    add_executable(fl_frame_metadata_contract test/fl_frame_metadata_contract.cpp)
    target_include_directories(fl_frame_metadata_contract PRIVATE include src)
    add_test(NAME frame_metadata_contract COMMAND fl_frame_metadata_contract)
    add_executable(fl_read_ledger test/fl_read_ledger.cpp)
    target_include_directories(fl_read_ledger PRIVATE include src)
    add_test(NAME read_ledger COMMAND fl_read_ledger)
    set_tests_properties(read_ledger PROPERTIES TIMEOUT 10)
    add_executable(fl_session_contract test/fl_session_contract.cpp)
    target_link_libraries(fl_session_contract PRIVATE framelink)
    add_test(NAME session_contract COMMAND fl_session_contract)
    add_executable(fl_session_optional_tracks test/fl_session_optional_tracks.cpp)
    target_link_libraries(fl_session_optional_tracks PRIVATE framelink)
    add_test(NAME session_optional_tracks COMMAND fl_session_optional_tracks)
    enable_language(C)
    add_executable(fl_session_c_api test/fl_session_c_api.c)
    set_target_properties(fl_session_c_api PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(fl_session_c_api PRIVATE framelink)
    add_test(NAME session_contract_c_api COMMAND fl_session_c_api)
    add_executable(fl_memory_boundary test/fl_memory_boundary.cpp)
    target_link_libraries(fl_memory_boundary PRIVATE framelink)
    add_test(NAME memory_boundary COMMAND fl_memory_boundary)
    set_tests_properties(memory_boundary PROPERTIES TIMEOUT 10)
    if(UNIX)
        add_executable(fl_shared_cpu_reconnect test/fl_shared_cpu_reconnect.cpp)
        target_link_libraries(fl_shared_cpu_reconnect PRIVATE framelink)
        add_test(NAME shared_cpu_reconnect COMMAND fl_shared_cpu_reconnect)
        set_tests_properties(shared_cpu_reconnect PROPERTIES TIMEOUT 60)
        # Sends hostile control messages through the internal IPC class, which
        # the library does not export: compile its own copy.
        add_executable(fl_shared_cpu_eos test/fl_shared_cpu_eos.cpp src/fl_ipc_posix.cpp)
        target_include_directories(fl_shared_cpu_eos PRIVATE src)
        target_link_libraries(fl_shared_cpu_eos PRIVATE framelink)
        add_test(NAME shared_cpu_eos COMMAND fl_shared_cpu_eos)
        set_tests_properties(shared_cpu_eos PROPERTIES TIMEOUT 30)
        add_executable(fl_shared_cpu_channel_c test/fl_shared_cpu_channel_c.c)
        set_target_properties(fl_shared_cpu_channel_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
        target_link_libraries(fl_shared_cpu_channel_c PRIVATE framelink)
        add_test(NAME shared_cpu_channel_c COMMAND fl_shared_cpu_channel_c)
        add_executable(fl_shared_cpu_channel test/fl_shared_cpu_channel.cpp)
        target_link_libraries(fl_shared_cpu_channel PRIVATE framelink)
        add_test(NAME shared_cpu_channel COMMAND fl_shared_cpu_channel)
        set_tests_properties(shared_cpu_channel PROPERTIES TIMEOUT 30)
        add_executable(fl_shared_cpu_release test/fl_shared_cpu_release.cpp src/fl_ipc_posix.cpp)
        target_include_directories(fl_shared_cpu_release PRIVATE src include)
        target_link_libraries(fl_shared_cpu_release PRIVATE framelink Threads::Threads)
        add_test(NAME shared_cpu_release COMMAND fl_shared_cpu_release)
        set_tests_properties(shared_cpu_release PROPERTIES TIMEOUT 30)
        add_executable(fl_shared_cpu_control test/fl_shared_cpu_control.cpp src/fl_ipc_posix.cpp)
        target_include_directories(fl_shared_cpu_control PRIVATE src include)
        target_link_libraries(fl_shared_cpu_control PRIVATE framelink Threads::Threads)
        add_test(NAME shared_cpu_control COMMAND fl_shared_cpu_control)
        set_tests_properties(shared_cpu_control PROPERTIES TIMEOUT 30)
        add_executable(fl_shared_cpu_imported_pool test/fl_shared_cpu_imported_pool.cpp)
        target_link_libraries(fl_shared_cpu_imported_pool PRIVATE framelink)
        add_test(NAME shared_cpu_imported_pool COMMAND fl_shared_cpu_imported_pool)
        set_tests_properties(shared_cpu_imported_pool PROPERTIES TIMEOUT 30)
        add_executable(fl_shared_cpu_allocation test/fl_shared_cpu_allocation.cpp)
        target_link_libraries(fl_shared_cpu_allocation PRIVATE framelink)
        add_test(NAME shared_cpu_allocation COMMAND fl_shared_cpu_allocation)
        set_tests_properties(shared_cpu_allocation PROPERTIES TIMEOUT 30)
    endif()
    if(WIN32)
        add_executable(fl_shared_cpu_channel_win test/fl_shared_cpu_channel_win.cpp)
        target_link_libraries(fl_shared_cpu_channel_win PRIVATE framelink Threads::Threads)
        add_test(NAME shared_cpu_channel_win COMMAND fl_shared_cpu_channel_win)
        set_tests_properties(shared_cpu_channel_win PROPERTIES TIMEOUT 30)
        add_executable(fl_shared_cpu_channel_c test/fl_shared_cpu_channel_c.c)
        set_target_properties(fl_shared_cpu_channel_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
        target_link_libraries(fl_shared_cpu_channel_c PRIVATE framelink)
        add_test(NAME shared_cpu_channel_c COMMAND fl_shared_cpu_channel_c)
        add_executable(fl_shared_cpu_control_win test/fl_shared_cpu_control_win.cpp)
        target_link_libraries(fl_shared_cpu_control_win PRIVATE framelink Threads::Threads)
        add_test(NAME shared_cpu_control_win COMMAND fl_shared_cpu_control_win)
        set_tests_properties(shared_cpu_control_win PROPERTIES TIMEOUT 30)
        add_executable(fl_shared_cpu_pipe_win test/fl_shared_cpu_pipe_win.cpp)
        target_include_directories(fl_shared_cpu_pipe_win PRIVATE include src)
        target_link_libraries(fl_shared_cpu_pipe_win PRIVATE framelink)
        add_test(NAME shared_cpu_pipe_win COMMAND fl_shared_cpu_pipe_win)
        set_tests_properties(shared_cpu_pipe_win PROPERTIES TIMEOUT 20)
        add_executable(fl_shared_cpu_imported_pool_win test/fl_shared_cpu_imported_pool_win.cpp)
        target_link_libraries(fl_shared_cpu_imported_pool_win PRIVATE framelink)
        add_test(NAME shared_cpu_imported_pool_win COMMAND fl_shared_cpu_imported_pool_win)
        set_tests_properties(shared_cpu_imported_pool_win PROPERTIES TIMEOUT 30)
        add_executable(fl_shared_cpu_allocation_win test/fl_shared_cpu_allocation_win.cpp)
        target_link_libraries(fl_shared_cpu_allocation_win PRIVATE framelink)
        add_test(NAME shared_cpu_allocation_win COMMAND fl_shared_cpu_allocation_win)
        set_tests_properties(shared_cpu_allocation_win PROPERTIES TIMEOUT 30)
    endif()
    add_executable(fl_shared_cpu_pool test/fl_shared_cpu_pool.cpp)
    target_link_libraries(fl_shared_cpu_pool PRIVATE framelink)
    add_test(NAME shared_cpu_pool COMMAND fl_shared_cpu_pool)
    set_tests_properties(shared_cpu_pool PROPERTIES TIMEOUT 10)
    add_executable(fl_shared_cpu_contract test/fl_shared_cpu_contract.cpp)
    target_link_libraries(fl_shared_cpu_contract PRIVATE framelink)
    add_test(NAME shared_cpu_contract COMMAND fl_shared_cpu_contract)
    add_executable(fl_shared_cpu_c_api test/fl_shared_cpu_c_api.c)
    set_target_properties(fl_shared_cpu_c_api PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(fl_shared_cpu_c_api PRIVATE framelink)
    add_test(NAME shared_cpu_contract_c_api COMMAND fl_shared_cpu_c_api)
    set_tests_properties(shared_cpu_contract shared_cpu_contract_c_api PROPERTIES TIMEOUT 10)
    add_executable(fl_memory_contract test/fl_memory_contract.cpp)
    target_link_libraries(fl_memory_contract PRIVATE framelink)
    add_test(NAME memory_contract COMMAND fl_memory_contract)
    add_executable(fl_memory_c_api test/fl_memory_c_api.c)
    set_target_properties(fl_memory_c_api PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(fl_memory_c_api PRIVATE framelink)
    add_test(NAME memory_contract_c_api COMMAND fl_memory_c_api)
    set_tests_properties(memory_contract memory_contract_c_api PROPERTIES TIMEOUT 10)
    if(WIN32)
        add_executable(fl_device_owner_win test/fl_device_owner_win.cpp)
        target_link_libraries(fl_device_owner_win PRIVATE framelink d3d11 dxgi)
        add_test(NAME device_owner_win COMMAND fl_device_owner_win)
        set_tests_properties(device_owner_win PROPERTIES TIMEOUT 30)
        add_executable(fl_device_owner_faults_win test/fl_device_owner_faults_win.cpp)
        target_link_libraries(fl_device_owner_faults_win PRIVATE framelink d3d11 dxgi)
        add_test(NAME device_owner_faults_win COMMAND fl_device_owner_faults_win)
        set_tests_properties(device_owner_faults_win PROPERTIES TIMEOUT 30)
        add_executable(fl_read_lease_d3d11 test/fl_read_lease_d3d11.cpp)
        target_link_libraries(fl_read_lease_d3d11 PRIVATE framelink d3d11 dxgi d3dcompiler)
        add_test(NAME read_lease_d3d11 COMMAND fl_read_lease_d3d11)
        add_test(NAME read_lease_d3d11_producer_death COMMAND fl_read_lease_d3d11 --producer-death)
        add_test(NAME read_lease_d3d11_delayed_completion COMMAND fl_read_lease_d3d11 --delayed-completion)
        add_test(NAME read_lease_d3d11_producer_death_gpu_sync COMMAND fl_read_lease_d3d11 --producer-death-gpu-sync)
        set_tests_properties(read_lease_d3d11 read_lease_d3d11_producer_death read_lease_d3d11_delayed_completion
            read_lease_d3d11_producer_death_gpu_sync PROPERTIES TIMEOUT 20)
        add_executable(fl_ipc_framing_win test/fl_ipc_framing_win.cpp src/fl_ipc_win32.cpp src/fl_trace.cpp)
        target_include_directories(fl_ipc_framing_win PRIVATE include src)
        add_test(NAME ipc_framing_win COMMAND fl_ipc_framing_win)
        set_tests_properties(ipc_framing_win PROPERTIES TIMEOUT 20)
        add_executable(fl_import_failure_win test/fl_import_failure_win.cpp src/fl_ipc_win32.cpp src/fl_trace.cpp src/framelink_memory.cpp)
        target_include_directories(fl_import_failure_win PRIVATE include src)
        target_link_libraries(fl_import_failure_win PRIVATE d3d11 dxgi)
        add_test(NAME import_failure_win COMMAND fl_import_failure_win)
        set_tests_properties(import_failure_win PROPERTIES TIMEOUT 20)
        add_executable(fl_external_pool_win test/fl_external_pool_win.cpp)
        target_link_libraries(fl_external_pool_win PRIVATE framelink d3d11 dxgi)
        foreach(_format 1 2 3 4)
            add_test(NAME external_pool_${_format} COMMAND fl_external_pool_win ${_format})
            set_tests_properties(external_pool_${_format} PROPERTIES TIMEOUT 20)
        endforeach()
    endif()
    if(UNIX AND NOT ANDROID)
        add_executable(fl_external_pool_linux test/fl_external_pool_linux.cpp)
        target_link_libraries(fl_external_pool_linux PRIVATE framelink PkgConfig::GBM PkgConfig::DRM)
        foreach(_format 1 2 3 4)
            add_test(NAME external_pool_${_format} COMMAND fl_external_pool_linux ${_format})
            set_tests_properties(external_pool_${_format} PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
        endforeach()
        # Linux counterpart of flSnapshotD3D11ConsumerPool (FAR5 relay pools).
        add_executable(fl_dmabuf_pool_snapshot test/fl_dmabuf_pool_snapshot.cpp)
        target_link_libraries(fl_dmabuf_pool_snapshot PRIVATE framelink)
        add_test(NAME dmabuf_pool_snapshot COMMAND fl_dmabuf_pool_snapshot)
        set_tests_properties(dmabuf_pool_snapshot PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77 LABELS "gpu")
    endif()
    if(ANDROID)
        add_executable(fl_external_pool_android test/fl_external_pool_android.cpp)
        target_link_libraries(fl_external_pool_android PRIVATE framelink dl)
        foreach(_format 1 2 3 4)
            add_test(NAME external_pool_${_format} COMMAND fl_external_pool_android ${_format})
            add_test(NAME external_pool_broker_${_format} COMMAND fl_external_pool_android ${_format} broker)
            set_tests_properties(external_pool_${_format} external_pool_broker_${_format} PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
        endforeach()
        # Android counterpart of flSnapshotD3D11ConsumerPool / flSnapshotDmabufConsumerPool.
        add_executable(fl_ahb_pool_snapshot test/fl_ahb_pool_snapshot.cpp)
        target_link_libraries(fl_ahb_pool_snapshot PRIVATE framelink dl)
        add_test(NAME ahb_pool_snapshot COMMAND fl_ahb_pool_snapshot)
        set_tests_properties(ahb_pool_snapshot PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77 LABELS "gpu")
    endif()
    add_executable(fl_buffer_references test/fl_buffer_references.cpp)
    target_link_libraries(fl_buffer_references PRIVATE framelink)
    add_test(NAME buffer_references COMMAND fl_buffer_references)
    set_tests_properties(buffer_references PROPERTIES TIMEOUT 20)
    add_executable(fl_submit_ownership test/fl_submit_ownership.cpp)
    target_link_libraries(fl_submit_ownership PRIVATE framelink)
    add_test(NAME submit_ownership COMMAND fl_submit_ownership)
    set_tests_properties(submit_ownership PROPERTIES TIMEOUT 15 SKIP_RETURN_CODE 77)
    add_executable(fl_memory_resource test/fl_memory_resource.cpp)
    target_link_libraries(fl_memory_resource PRIVATE framelink)
    foreach(_format 1 2 3 4)
        add_test(NAME memory_resource_${_format} COMMAND fl_memory_resource ${_format})
        set_tests_properties(memory_resource_${_format} PROPERTIES TIMEOUT 15 SKIP_RETURN_CODE 77)
    endforeach()
    find_package(Threads REQUIRED)
    if(WIN32)
        set(FL_TEST_IPC_SOURCE src/fl_ipc_win32.cpp)
    else()
        set(FL_TEST_IPC_SOURCE src/fl_ipc_posix.cpp)
        add_executable(fl_ipc_capacity test/fl_ipc_capacity.cpp ${FL_TEST_IPC_SOURCE})
        target_include_directories(fl_ipc_capacity PRIVATE src include)
        target_link_libraries(fl_ipc_capacity PRIVATE Threads::Threads)
        add_test(NAME ipc_expanded_capacity COMMAND fl_ipc_capacity)
        set_tests_properties(ipc_expanded_capacity PROPERTIES TIMEOUT 15)
        add_executable(fl_ipc_adopt test/fl_ipc_adopt.cpp ${FL_TEST_IPC_SOURCE})
        target_include_directories(fl_ipc_adopt PRIVATE src include)
        target_link_libraries(fl_ipc_adopt PRIVATE Threads::Threads)
        add_test(NAME ipc_connected_fd COMMAND fl_ipc_adopt)
        set_tests_properties(ipc_connected_fd PROPERTIES TIMEOUT 5)
    endif()
    add_executable(fl_frame_metadata test/fl_frame_metadata.cpp ${FL_TEST_IPC_SOURCE})
    target_link_libraries(fl_frame_metadata PRIVATE framelink)
    add_test(NAME frame_metadata COMMAND fl_frame_metadata)
    set_tests_properties(frame_metadata PROPERTIES TIMEOUT 20)

    add_executable(fl_expanded_pool test/fl_expanded_pool.cpp ${FL_TEST_IPC_SOURCE})
    target_include_directories(fl_expanded_pool PRIVATE src)
    target_link_libraries(fl_expanded_pool PRIVATE framelink Threads::Threads)
    add_test(NAME expanded_pool COMMAND fl_expanded_pool)
    set_tests_properties(expanded_pool PROPERTIES TIMEOUT 30 LABELS "gpu;integration")
    add_executable(fl_receive_queue test/fl_receive_queue.cpp)
    target_link_libraries(fl_receive_queue PRIVATE framelink Threads::Threads)
    add_test(NAME receive_queue COMMAND fl_receive_queue)
    set_tests_properties(receive_queue PROPERTIES TIMEOUT 30 LABELS "gpu;integration")
    add_executable(fl_producer_credit test/fl_producer_credit.cpp)
    target_include_directories(fl_producer_credit PRIVATE src include)
    target_link_libraries(fl_producer_credit PRIVATE framelink Threads::Threads)
    add_test(NAME producer_credit COMMAND fl_producer_credit)
    set_tests_properties(producer_credit PROPERTIES TIMEOUT 30 LABELS "gpu;integration")
    if(WIN32)
        # Separate binaries because the D3D11 path draws on the GPU, which is
        # what makes the fence wait meaningful.
        add_executable(fl_consume test/fl_consume.cpp)
        target_link_libraries(fl_consume PRIVATE framelink d3d11)
        add_executable(fl_produce test/fl_produce.cpp)
        target_link_libraries(fl_produce PRIVATE framelink d3d11)
        set(FL_CONSUMER $<TARGET_FILE:fl_consume>)
        set(FL_PRODUCER $<TARGET_FILE:fl_produce>)
        set(FL_CONSUMER_ARGS flci 20)
        set(FL_PRODUCER_ARGS flci 400 0)
    else()
        # One binary, both roles: the POSIX path touches pixels through
        # flImageMap, so there is no GPU code to keep apart.
        add_executable(fl_roundtrip test/fl_roundtrip_posix.cpp)
        target_link_libraries(fl_roundtrip PRIVATE framelink)
        set(FL_CONSUMER $<TARGET_FILE:fl_roundtrip>)
        set(FL_PRODUCER $<TARGET_FILE:fl_roundtrip>)
        set(FL_CONSUMER_ARGS consume flci 20)
        set(FL_PRODUCER_ARGS produce flci 400)
    endif()

    # The consumer is the test: it exits non-zero on any pixel mismatch.
    add_test(NAME roundtrip
             COMMAND ${CMAKE_COMMAND}
                     -DCONSUMER=${FL_CONSUMER} -DPRODUCER=${FL_PRODUCER}
                     "-DCONSUMER_ARGS=${FL_CONSUMER_ARGS}"
                     "-DPRODUCER_ARGS=${FL_PRODUCER_ARGS}"
                     -P ${CMAKE_CURRENT_SOURCE_DIR}/test/run_roundtrip.cmake)

    # Same verification across a producer detach/reattach - the case a channel
    # sees every time one presenter leaves and the next takes the slot. It is a
    # separate test because the failure it guards against (a fence carried over
    # to a producer whose counter restarts at 1) looks nothing like the failure
    # the plain round trip catches.
    if(WIN32)
        add_test(NAME roundtrip_reattach
                 COMMAND ${CMAKE_COMMAND}
                         -DCONSUMER=${FL_CONSUMER} -DPRODUCER=${FL_PRODUCER}
                         "-DCONSUMER_ARGS=flre;20;0;1"
                         "-DPRODUCER_ARGS=flre;400;0;1"
                         -P ${CMAKE_CURRENT_SOURCE_DIR}/test/run_roundtrip.cmake)
    endif()
endif()

if(FRAMELINK_BUILD_TESTS AND ANDROID)
    add_executable(fl_android_connected_fd test/fl_android_connected_fd.cpp)
    target_link_libraries(fl_android_connected_fd PRIVATE framelink android)
    add_test(NAME android_connected_fd COMMAND fl_android_connected_fd)
    set_tests_properties(android_connected_fd PROPERTIES TIMEOUT 15)
endif()

# --- GStreamer elements (gst/) ----------------------------------------------
# framelinksrc + framelinksink: any GStreamer pipeline as a framelink producer
# or consumer. Optional on purpose - the core library stays dependency-free,
# and the plugin quietly skips itself where GStreamer is absent (Android).
if(FRAMELINK_BUILD_GST AND NOT ANDROID)
    set(FL_GST_FOUND FALSE)
    if(WIN32)
        # Official GStreamer MSVC runtime + development MSIs; the devel MSI
        # sets GSTREAMER_1_0_ROOT_MSVC_X86_64 (same detection vkrender uses).
        set(FL_GST_ROOT "$ENV{GSTREAMER_1_0_ROOT_MSVC_X86_64}")
        foreach(_cand "C:/gstreamer/1.0/msvc_x86_64"
                      "C:/Program Files/gstreamer/1.0/msvc_x86_64")
            if(NOT FL_GST_ROOT AND EXISTS "${_cand}/lib/gstreamer-1.0.lib")
                set(FL_GST_ROOT "${_cand}")
            endif()
        endforeach()
        if(EXISTS "${FL_GST_ROOT}/lib/gstreamer-1.0.lib")
            set(FL_GST_FOUND TRUE)
            add_library(gstframelink MODULE gst/gstframelink.cpp)
            target_include_directories(gstframelink PRIVATE
                "${FL_GST_ROOT}/include/gstreamer-1.0"
                "${FL_GST_ROOT}/include/glib-2.0"
                "${FL_GST_ROOT}/lib/glib-2.0/include"
                "${FL_GST_ROOT}/lib/gstreamer-1.0/include")
            target_link_directories(gstframelink PRIVATE "${FL_GST_ROOT}/lib")
            target_link_libraries(gstframelink PRIVATE framelink d3d11
                gstreamer-1.0.lib gstbase-1.0.lib gstvideo-1.0.lib
                gobject-2.0.lib glib-2.0.lib)
            if(EXISTS "${FL_GST_ROOT}/lib/gstd3d11-1.0.lib")
                target_link_libraries(gstframelink PRIVATE gstd3d11-1.0.lib)
                target_compile_definitions(gstframelink PRIVATE FL_GST_D3D11=1)
                set(FL_GST_D3D11_FOUND TRUE)
            endif()
            target_compile_definitions(gstframelink PRIVATE _CRT_SECURE_NO_WARNINGS)
        endif()
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(FL_GST QUIET IMPORTED_TARGET
                gstreamer-1.0>=1.20 gstreamer-base-1.0 gstreamer-video-1.0)
            if(FL_GST_FOUND)
                add_library(gstframelink MODULE gst/gstframelink.cpp)
                target_link_libraries(gstframelink PRIVATE framelink PkgConfig::FL_GST)
                pkg_check_modules(FL_GST_ALLOCATORS REQUIRED IMPORTED_TARGET gstreamer-allocators-1.0)
                target_link_libraries(gstframelink PRIVATE PkgConfig::FL_GST_ALLOCATORS)
                target_compile_definitions(gstframelink PRIVATE FL_GST_DMABUF=1)
                pkg_check_modules(FL_READBACK_EGL QUIET IMPORTED_TARGET egl glesv2)
                if(FL_READBACK_EGL_FOUND)
                    target_link_libraries(gstframelink PRIVATE PkgConfig::FL_READBACK_EGL PkgConfig::GBM PkgConfig::DRM)
                    target_compile_definitions(gstframelink PRIVATE FL_GST_EGL_READBACK=1)
                endif()
            endif()
        endif()
    endif()
    if(FL_GST_FOUND)
        target_compile_definitions(gstframelink PRIVATE
            PACKAGE="framelink" PACKAGE_VERSION="${PROJECT_VERSION}")
        message(STATUS "framelink: building GStreamer elements (gstframelink)")
    else()
        message(STATUS "framelink: GStreamer not found - skipping the elements")
    endif()
endif()

include(GNUInstallDirs)
# Install rules and the CMake/pkg-config packages are at the end of this file.

if(FRAMELINK_BUILD_TESTS)
    add_executable(fl_nv12_layout test/fl_nv12_layout.cpp)
    target_include_directories(fl_nv12_layout PRIVATE include src)
    add_test(NAME nv12_layout COMMAND fl_nv12_layout)
    add_executable(fl_nv21 test/fl_nv21.cpp)
    target_include_directories(fl_nv21 PRIVATE src)
    add_test(NAME nv21_conversion COMMAND fl_nv21)
    if(UNIX AND NOT ANDROID)
        add_executable(fl_nv12_roundtrip test/fl_nv12_roundtrip.cpp)
        target_link_libraries(fl_nv12_roundtrip PRIVATE framelink PkgConfig::DRM)
        add_test(NAME nv12_roundtrip COMMAND fl_nv12_roundtrip)
        set_tests_properties(nv12_roundtrip PROPERTIES TIMEOUT 25)
    endif()
endif()

if(FRAMELINK_BUILD_TESTS AND FL_GST_FOUND AND UNIX AND NOT ANDROID)
    pkg_check_modules(FL_GST_APP REQUIRED IMPORTED_TARGET gstreamer-app-1.0)
    # Decision 7: which common sinks hold the last frame (diagnostic, not a test;
    # docs/m7/sink-hold).
    add_executable(fl_sink_hold test/fl_sink_hold.cpp)
    target_link_libraries(fl_sink_hold PRIVATE PkgConfig::FL_GST PkgConfig::FL_GST_APP)
    if(FL_READBACK_EGL_FOUND)
        add_executable(fl_gst_egl_readback test/fl_gst_egl_readback.cpp)
        target_link_libraries(fl_gst_egl_readback PRIVATE framelink PkgConfig::FL_GST PkgConfig::FL_GST_APP)
        add_test(NAME gst_egl_readback COMMAND fl_gst_egl_readback $<TARGET_FILE:gstframelink>)
        set_tests_properties(gst_egl_readback PROPERTIES TIMEOUT 90)
    endif()
    add_executable(fl_gst_native_producer_linux test/fl_gst_native_producer_linux.cpp)
    target_link_libraries(fl_gst_native_producer_linux PRIVATE framelink PkgConfig::FL_GST PkgConfig::FL_GST_APP PkgConfig::FL_GST_ALLOCATORS)
    add_test(NAME gst_native_producer_linux COMMAND fl_gst_native_producer_linux $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_native_producer_linux PROPERTIES TIMEOUT 20)
    add_executable(fl_gst_native_source test/fl_gst_native_source.cpp)
    target_link_libraries(fl_gst_native_source PRIVATE framelink PkgConfig::FL_GST PkgConfig::FL_GST_APP PkgConfig::FL_GST_ALLOCATORS)
    add_test(NAME gst_native_source COMMAND fl_gst_native_source $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_native_source PROPERTIES TIMEOUT 15)
    add_executable(fl_gst_nv12 test/fl_gst_nv12.cpp)
    target_link_libraries(fl_gst_nv12 PRIVATE PkgConfig::FL_GST PkgConfig::FL_GST_APP)
    add_test(NAME gst_nv12_roundtrip COMMAND fl_gst_nv12 $<TARGET_FILE:gstframelink>)
    add_test(NAME gst_rgb10a2_roundtrip COMMAND fl_gst_nv12 $<TARGET_FILE:gstframelink> rgb10a2)
    set_tests_properties(gst_nv12_roundtrip gst_rgb10a2_roundtrip PROPERTIES TIMEOUT 30)
endif()

# Shared native relay tests (test/fl_gst_native_relay.cpp): one list of
# test-name suffix | mode flag pairs, registered with _win or _linux.
set(FL_NATIVE_RELAY_TESTS
    local_session|relay-local-session
    local_source_control|relay-local-source-control
    local_process|relay-local-process
    local_pool_failures|relay-local-pool-failures
    local_three_process|relay-local-three-process
    local_three_process_av|relay-three-local-av
    local_replacement|relay-local-replacement
    local_recovery|relay-local-recovery
    local_bin|relay-local-bin
    local_bin_negatives|relay-local-bin-negatives
    setup_negatives|relay-setup-negatives
    video_event_controls|video-relay-event-controls
    supervisor_controls|relay-supervisor-controls
    local_bin_pause|relay-local-bin-pause|45
    local_bin_paused_cancel|relay-local-bin-paused-cancel|45
    bin|bin-relay
    lease|lease-relay
    bin_cancel|bin-relay-cancel
    bin_events|bin-relay-events
    bin_supervised_downstream|bin-relay-supervised-downstream
    bin_supervised_upstream|bin-relay-supervised-upstream
    pool_lifetime|relay-pool-lifetime|120
    authenticated_pool|relay-authenticated-pool
    local_pool|relay-local-pool
    local_cancel_downstream|relay-local-cancel-downstream
    local_cancel_upstream|relay-local-cancel-upstream
    local_events|relay-local-events
    pool_controls|relay-pool-controls
    av|relay-av-diagnostic|60
    process|relay-process-diagnostic|60
    reservation|relay-reservation-diagnostic|60
    death|relay-death-diagnostic|60
    downstream_death|relay-downstream-death-diagnostic|60
    cancel|relay-cancel-diagnostic|60
    automatic_negative|automatic-relay-negative
    decoder|relay-decoder-diagnostic|60)
# Each entry is name|flag, or name|flag|timeout (seconds, default 30).
function(fl_add_native_relay_tests suffix)
    foreach(_pair ${FL_NATIVE_RELAY_TESTS})
        string(REPLACE "|" ";" _parts "${_pair}")
        list(GET _parts 0 _name)
        list(GET _parts 1 _flag)
        set(_timeout 30)
        list(LENGTH _parts _count)
        if(_count GREATER 2)
            list(GET _parts 2 _timeout)
        endif()
        add_test(NAME gst_relay_${_name}_${suffix} COMMAND fl_gst_native_relay $<TARGET_FILE:gstframelink> --${_flag})
        set_tests_properties(gst_relay_${_name}_${suffix} PROPERTIES TIMEOUT ${_timeout} LABELS "gpu")
    endforeach()
    # The hardware-decoder relay skips where its decoder is not available
    # (Linux until phase 5).
    set_tests_properties(gst_relay_decoder_${suffix} PROPERTIES SKIP_RETURN_CODE 77)
endfunction()
if(FRAMELINK_BUILD_TESTS AND FL_GST_FOUND AND WIN32)
    add_executable(fl_gst_native_epoch_c_api test/fl_gst_native_epoch_c_api.c)
    set_target_properties(fl_gst_native_epoch_c_api PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(fl_gst_native_epoch_c_api PRIVATE framelink_gst_session)
    add_test(NAME gst_native_epoch_c_api COMMAND fl_gst_native_epoch_c_api)
    if(FL_GST_D3D11_FOUND)
    add_executable(fl_gst_native_source_win test/fl_gst_native_source_win.cpp)
    target_include_directories(fl_gst_native_source_win PRIVATE
        "${FL_GST_ROOT}/lib/gstreamer-1.0/include"
        "${FL_GST_ROOT}/include/gstreamer-1.0" "${FL_GST_ROOT}/include/glib-2.0"
        "${FL_GST_ROOT}/lib/glib-2.0/include")
    target_link_directories(fl_gst_native_source_win PRIVATE "${FL_GST_ROOT}/lib")
    target_link_libraries(fl_gst_native_source_win PRIVATE framelink gstreamer-1.0.lib gstapp-1.0.lib gstvideo-1.0.lib gstd3d11-1.0.lib gobject-2.0.lib glib-2.0.lib)
    add_executable(fl_gst_local_native_bench_win test/fl_gst_local_native_bench.cpp)
    target_include_directories(fl_gst_local_native_bench_win PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,INCLUDE_DIRECTORIES>)
    target_link_directories(fl_gst_local_native_bench_win PRIVATE "${FL_GST_ROOT}/lib")
    target_link_libraries(fl_gst_local_native_bench_win PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,LINK_LIBRARIES> framelink_gst_session gio-2.0.lib d3d11 psapi)
    add_executable(fl_gst_local_decoder_win test/fl_gst_local_decoder_win.cpp)
    target_include_directories(fl_gst_local_decoder_win PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,INCLUDE_DIRECTORIES>)
    target_link_directories(fl_gst_local_decoder_win PRIVATE "${FL_GST_ROOT}/lib")
    target_link_libraries(fl_gst_local_decoder_win PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,LINK_LIBRARIES> framelink_gst_session gio-2.0.lib d3d11)
    add_executable(fl_gst_local_decoder_rate_win test/fl_gst_local_decoder_rate_win.cpp)
    target_include_directories(fl_gst_local_decoder_rate_win PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,INCLUDE_DIRECTORIES>)
    target_link_directories(fl_gst_local_decoder_rate_win PRIVATE "${FL_GST_ROOT}/lib")
    target_link_libraries(fl_gst_local_decoder_rate_win PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,LINK_LIBRARIES> framelink_gst_session gio-2.0.lib d3d11 psapi bcrypt)
    add_executable(fl_win_sha256_rows test/fl_win_sha256_rows.cpp)
    target_link_libraries(fl_win_sha256_rows PRIVATE bcrypt)
    add_test(NAME gst_native_bin_cancel_win COMMAND fl_gst_native_producer_win $<TARGET_FILE:gstframelink> --bin-cancel-diagnostic)
    set_tests_properties(gst_native_bin_cancel_win PROPERTIES TIMEOUT 20)

    add_test(NAME win_sha256_rows COMMAND fl_win_sha256_rows)
    set_tests_properties(win_sha256_rows PROPERTIES TIMEOUT 10)
    # Shared native relay tests (fl_gst_native_relay.cpp); the Linux build
    # registers the same modes with the _linux suffix.
    add_executable(fl_gst_native_relay test/fl_gst_native_relay.cpp runtime/av_rendezvous.cpp)
    target_include_directories(fl_gst_native_relay PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,INCLUDE_DIRECTORIES>)
    target_link_directories(fl_gst_native_relay PRIVATE "${FL_GST_ROOT}/lib")
    target_link_libraries(fl_gst_native_relay PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,LINK_LIBRARIES> framelink_gst_session gio-2.0.lib d3d11)
    fl_add_native_relay_tests(win)
    add_executable(fl_gst_native_producer_win test/fl_gst_native_producer_win.cpp)
    target_include_directories(fl_gst_native_producer_win PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,INCLUDE_DIRECTORIES>)
    target_link_directories(fl_gst_native_producer_win PRIVATE "${FL_GST_ROOT}/lib")
    target_sources(fl_gst_native_producer_win PRIVATE runtime/av_rendezvous.cpp)
    target_link_libraries(fl_gst_native_producer_win PRIVATE $<TARGET_PROPERTY:fl_gst_native_source_win,LINK_LIBRARIES> framelink_gst_session gio-2.0.lib d3d11)
    add_test(NAME gst_native_producer_win COMMAND fl_gst_native_producer_win $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_native_producer_win PROPERTIES TIMEOUT 60) # decision 4: was 20; took 18.7-19.5 s
    add_test(NAME gst_native_source_win COMMAND fl_gst_native_source_win $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_native_source_win PROPERTIES TIMEOUT 20)
    add_test(NAME gst_native_source_win_copy_negative COMMAND fl_gst_native_source_win $<TARGET_FILE:gstframelink> --copy-negative)
    set_tests_properties(gst_native_source_win_copy_negative PROPERTIES TIMEOUT 20)
    endif()
    add_executable(fl_gst_nv12 test/fl_gst_nv12.cpp)
    target_include_directories(fl_gst_nv12 PRIVATE
        "${FL_GST_ROOT}/include/gstreamer-1.0" "${FL_GST_ROOT}/include/glib-2.0"
        "${FL_GST_ROOT}/lib/glib-2.0/include")
    target_link_directories(fl_gst_nv12 PRIVATE "${FL_GST_ROOT}/lib")
    target_link_libraries(fl_gst_nv12 PRIVATE gstreamer-1.0.lib gstapp-1.0.lib
        gstvideo-1.0.lib gobject-2.0.lib glib-2.0.lib)
    add_test(NAME gst_nv12_roundtrip COMMAND fl_gst_nv12 $<TARGET_FILE:gstframelink>)
    add_test(NAME gst_rgb10a2_roundtrip COMMAND fl_gst_nv12 $<TARGET_FILE:gstframelink> rgb10a2)
    set_tests_properties(gst_nv12_roundtrip gst_rgb10a2_roundtrip PROPERTIES TIMEOUT 30)
endif()

if(FRAMELINK_BUILD_TESTS AND WIN32)
    add_executable(fl_nv12_win test/fl_nv12_win.cpp)
    target_link_libraries(fl_nv12_win PRIVATE framelink d3d11)
    add_test(NAME nv12_windows_roundtrip COMMAND ${CMAKE_COMMAND}
        -DPRODUCER=$<TARGET_FILE:fl_nv12_win> -DCONSUMER=$<TARGET_FILE:fl_nv12_win>
        "-DPRODUCER_ARGS=produce;flci-nv12" "-DCONSUMER_ARGS=consume;flci-nv12"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/run_roundtrip.cmake)
    set_tests_properties(nv12_windows_roundtrip PROPERTIES TIMEOUT 95)
    # M6 decision 13: D3D11 device loss, by test-only injection.
    # Physical device loss (decision 13 A3): driven by d13-adapter.ps1, not CTest.
    add_executable(fl_device_loss_stream_win test/fl_device_loss_stream_win.cpp)
    target_link_libraries(fl_device_loss_stream_win PRIVATE framelink d3d11 d3dcompiler)
    add_executable(fl_device_lost_win test/fl_device_lost_win.cpp)
    target_link_libraries(fl_device_lost_win PRIVATE framelink)
    add_test(NAME device_lost_windows COMMAND fl_device_lost_win)
    set_tests_properties(device_lost_windows PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77
        ENVIRONMENT FRAMELINK_TEST_FAULTS=device-removed-after=1)
endif()

if(FRAMELINK_BUILD_TESTS AND WIN32)
    add_test(NAME nv12_windows_1080p COMMAND ${CMAKE_COMMAND}
        -DPRODUCER=$<TARGET_FILE:fl_nv12_win> -DCONSUMER=$<TARGET_FILE:fl_nv12_win>
        "-DPRODUCER_ARGS=produce;flci-nv12-hd;1920;1080" "-DCONSUMER_ARGS=consume;flci-nv12-hd;1920;1080"
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/run_roundtrip.cmake)
    set_tests_properties(nv12_windows_1080p PROPERTIES TIMEOUT 95)
endif()

option(FRAMELINK_BUILD_SAMPLES "Build configurable producer/consumer validation tools" ON)
if(FRAMELINK_BUILD_SAMPLES)
    foreach(role producer consumer)
        add_executable(framelink_${role} samples/${role}.cpp samples/sample_common.cpp)
        target_link_libraries(framelink_${role} PRIVATE framelink)
        if(WIN32)
            target_link_libraries(framelink_${role} PRIVATE d3d11 dxgi)
        endif()
    endforeach()
endif()

if(FRAMELINK_BUILD_TESTS AND FRAMELINK_BUILD_SAMPLES AND NOT ANDROID)
    function(fl_sample_case name consumer_args producer_args)
        add_test(NAME sample_${name} COMMAND ${CMAKE_COMMAND}
            -DPRODUCER=$<TARGET_FILE:framelink_producer>
            -DCONSUMER=$<TARGET_FILE:framelink_consumer>
            "-DPRODUCER_ARGS=--channel;sample-${name};--frames;200;--fps;120;${producer_args}"
            "-DCONSUMER_ARGS=--channel;sample-${name};--frames;12;--size;130x66;${consumer_args}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/test/run_samples.cmake)
        set_tests_properties(sample_${name} PROPERTIES TIMEOUT 30)
    endfunction()
    fl_sample_case(bgra "--format;bgra;--pool;1" "")
    fl_sample_case(nv12 "--format;nv12;--pool;8" "--format;nv12")
    fl_sample_case(slow "--format;nv12;--delay-ms;20;--pool;2" "--format;nv12")
    fl_sample_case(metadata "--verify;0" "")
    fl_sample_case(reconnect "--format;nv12" "--reconnect-at;4")
    if(UNIX AND NOT ANDROID)
        # Deterministically exercise the legal release-after-peer-death result,
        # after the real release has relinquished ownership.
        add_library(fl_release_disconnect_shim SHARED test/fl_release_disconnect_shim.cpp)
        target_include_directories(fl_release_disconnect_shim PRIVATE include)
        target_link_libraries(fl_release_disconnect_shim PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME sample_release_disconnected COMMAND ${CMAKE_COMMAND}
            -DPRODUCER=$<TARGET_FILE:framelink_producer>
            -DCONSUMER=$<TARGET_FILE:framelink_consumer>
            -DRELEASE_SHIM=$<TARGET_FILE:fl_release_disconnect_shim>
            "-DPRODUCER_ARGS=--channel;sample-release-disconnected;--frames;200;--fps;120"
            "-DCONSUMER_ARGS=--channel;sample-release-disconnected;--frames;12;--size;130x66;--format;nv12"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/test/run_samples.cmake)
        set_tests_properties(sample_release_disconnected PROPERTIES TIMEOUT 30)
        add_test(NAME sample_consumed_disconnected COMMAND ${CMAKE_COMMAND}
            -DPRODUCER=$<TARGET_FILE:framelink_producer>
            -DCONSUMER=$<TARGET_FILE:framelink_consumer>
            -DRELEASE_SHIM=$<TARGET_FILE:fl_release_disconnect_shim>
            -DEXPECT_CONSUMED_INJECTION=1
            "-DPRODUCER_ARGS=--channel;sample-consumed-disconnected;--frames;200;--fps;120"
            "-DCONSUMER_ARGS=--channel;sample-consumed-disconnected;--frames;12;--size;130x66;--format;nv12;--gpu-sync;1"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/test/run_samples.cmake)
        set_tests_properties(sample_consumed_disconnected PROPERTIES TIMEOUT 30)
    endif()
    fl_sample_case(geometry "--format;nv12" "--size;194x98")
    fl_sample_case(slots "--channel;sample-slots.0" "--slots;2")
    fl_sample_case(gpu_sync "--format;nv12;--gpu-sync;1" "--submit;manual")
    add_test(NAME sample_invalid_cli COMMAND framelink_consumer --format nv12 --size 131x66)
    set_tests_properties(sample_invalid_cli PROPERTIES WILL_FAIL TRUE)
    add_test(NAME sample_wrong_role COMMAND framelink_producer --pool 4)
    set_tests_properties(sample_wrong_role PROPERTIES WILL_FAIL TRUE)
endif()

if(FRAMELINK_BUILD_TESTS AND FRAMELINK_BUILD_SAMPLES AND NOT ANDROID)
    add_test(NAME sample_corruption COMMAND ${CMAKE_COMMAND}
        -DPRODUCER=$<TARGET_FILE:framelink_producer> -DCONSUMER=$<TARGET_FILE:framelink_consumer>
        "-DPRODUCER_ARGS=--channel;sample-corruption;--frames;100;--fps;10;--corrupt-at;0"
        "-DCONSUMER_ARGS=--channel;sample-corruption;--size;130x66;--format;nv12;--frames;10"
        -DEXPECT_CONSUMER=1 -P ${CMAKE_CURRENT_SOURCE_DIR}/test/run_samples.cmake)
    set_tests_properties(sample_corruption PROPERTIES TIMEOUT 30)
endif()

if(FRAMELINK_BUILD_TESTS AND WIN32)
    add_executable(fl_disconnect_win test/fl_disconnect_win.cpp)
    target_link_libraries(fl_disconnect_win PRIVATE framelink)
    add_test(NAME disconnect_full_ring COMMAND fl_disconnect_win)
    set_tests_properties(disconnect_full_ring PROPERTIES TIMEOUT 10)
endif()

if(FRAMELINK_BUILD_TESTS)
    add_executable(fl_trace_test test/fl_trace_test.cpp)
    target_include_directories(fl_trace_test PRIVATE include)
    if(UNIX AND NOT ANDROID)
        target_link_libraries(fl_trace_test PRIVATE pthread)
    endif()
    add_test(NAME trace_disabled COMMAND fl_trace_test)
    set_tests_properties(trace_disabled PROPERTIES ENVIRONMENT "FRAMELINK_TRACE=")
    add_test(NAME trace_default_capacity COMMAND fl_trace_test capacity 4096)
    set_tests_properties(trace_default_capacity PROPERTIES ENVIRONMENT
        "FRAMELINK_TRACE=${CMAKE_CURRENT_BINARY_DIR}/trace-default;FRAMELINK_TRACE_EVENTS=")
    add_test(NAME trace_override_capacity COMMAND fl_trace_test capacity 8192)
    set_tests_properties(trace_override_capacity PROPERTIES ENVIRONMENT
        "FRAMELINK_TRACE=${CMAKE_CURRENT_BINARY_DIR}/trace-override;FRAMELINK_TRACE_EVENTS=8192")
    add_test(NAME trace_invalid_capacity COMMAND fl_trace_test capacity 4096)
    set_tests_properties(trace_invalid_capacity PROPERTIES ENVIRONMENT
        "FRAMELINK_TRACE=${CMAKE_CURRENT_BINARY_DIR}/trace-invalid;FRAMELINK_TRACE_EVENTS=invalid")
    add_test(NAME trace_bounded_concurrent COMMAND fl_trace_test)
    set_tests_properties(trace_bounded_concurrent PROPERTIES ENVIRONMENT
        "FRAMELINK_TRACE=${CMAKE_CURRENT_BINARY_DIR}/trace-test;FRAMELINK_TRACE_EVENTS=16")
endif()

if(FRAMELINK_BUILD_TESTS)
    add_test(NAME trace_thread_limit COMMAND fl_trace_test threads)
    set_tests_properties(trace_thread_limit PROPERTIES ENVIRONMENT
        "FRAMELINK_TRACE=${CMAKE_CURRENT_BINARY_DIR}/trace-threads;FRAMELINK_TRACE_EVENTS=16")
endif()

if(FRAMELINK_BUILD_TESTS)
    add_executable(fl_portable_map test/fl_portable_map.cpp)
    target_link_libraries(fl_portable_map PRIVATE framelink)
    add_test(NAME portable_map_nv12 COMMAND fl_portable_map nv12)
    add_test(NAME portable_map_rgba COMMAND fl_portable_map rgba)
    add_test(NAME portable_map_bgra COMMAND fl_portable_map bgra)
    add_test(NAME portable_map_rgb10a2 COMMAND fl_portable_map rgb10a2)
    set_tests_properties(portable_map_nv12 portable_map_rgba portable_map_bgra portable_map_rgb10a2 PROPERTIES TIMEOUT 20)
endif()

if(FRAMELINK_BUILD_TESTS AND WIN32)
    add_executable(fl_ready_timeout_win test/fl_ready_timeout_win.cpp)
    target_link_libraries(fl_ready_timeout_win PRIVATE framelink d3d11)
    add_test(NAME ready_fence_timeout COMMAND fl_ready_timeout_win)
    set_tests_properties(ready_fence_timeout PROPERTIES TIMEOUT 10)
endif()

# framelink_vulkan.h tests. Headers are a pinned Khronos release on every
# platform (no SDK install); the loader is opened at run time, so a machine
# without Vulkan builds everything and the hardware tests skip (77).
option(FRAMELINK_BUILD_VULKAN_TESTS "Build the Vulkan interop tests (downloads pinned Vulkan-Headers)" ON)
if(FRAMELINK_BUILD_TESTS AND FRAMELINK_BUILD_VULKAN_TESTS)
    include(FetchContent)
    FetchContent_Declare(framelink_vulkan_headers
        URL https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/vulkan-sdk-1.3.296.0.tar.gz
        URL_HASH SHA256=1e872a0be3890784bbe68dcd89b7e017fed77ba95820841848718c98bda6dc33
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
        SOURCE_SUBDIR no-cmake-project) # headers only; do not add Khronos' project
    FetchContent_MakeAvailable(framelink_vulkan_headers)
    add_library(fl_vulkan_headers INTERFACE)
    target_include_directories(fl_vulkan_headers SYSTEM INTERFACE ${framelink_vulkan_headers_SOURCE_DIR}/include)

    enable_language(C)
    add_executable(fl_vulkan_header test/fl_vulkan_header.c)
    set_target_properties(fl_vulkan_header PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(fl_vulkan_header PRIVATE framelink fl_vulkan_headers)
    add_test(NAME vulkan_header_contract COMMAND fl_vulkan_header)
    set_tests_properties(vulkan_header_contract PROPERTIES TIMEOUT 10)

    add_executable(fl_vulkan test/fl_vulkan.cpp)
    target_link_libraries(fl_vulkan PRIVATE framelink fl_vulkan_headers ${CMAKE_DL_LIBS})
    foreach(_mode formats ordering adapter generation nv12-slots)
        add_test(NAME vulkan_${_mode} COMMAND fl_vulkan --${_mode})
        set_tests_properties(vulkan_${_mode} PROPERTIES TIMEOUT 60 SKIP_RETURN_CODE 77 LABELS "gpu")
    endforeach()
endif()

if(FRAMELINK_BUILD_TESTS AND UNIX)
    add_executable(fl_sync_fd_test test/fl_sync_fd.cpp)
    target_link_libraries(fl_sync_fd_test PRIVATE framelink)
    add_test(NAME sync_fd_contract COMMAND fl_sync_fd_test)
    set_tests_properties(sync_fd_contract PROPERTIES TIMEOUT 10)
    # M6 decision 13: device loss through fences, by test-only injection.
    add_executable(fl_device_lost_test test/fl_device_lost.cpp)
    target_link_libraries(fl_device_lost_test PRIVATE framelink)
    add_test(NAME device_lost_ready_fence COMMAND fl_device_lost_test ready)
    add_test(NAME device_lost_lease_fence COMMAND fl_device_lost_test lease)
    set_tests_properties(device_lost_ready_fence PROPERTIES TIMEOUT 10 ENVIRONMENT FRAMELINK_TEST_FAULTS=ready-error=2)
    set_tests_properties(device_lost_lease_fence PROPERTIES TIMEOUT 10 ENVIRONMENT FRAMELINK_TEST_FAULTS=lease-error=1)
endif()

# Android GStreamer SDK ships static libraries. Register gstframelink in the
# APK's native initialization with GST_PLUGIN_STATIC_REGISTER(framelink).
set(FRAMELINK_GST_ANDROID_ROOT "" CACHE PATH "GStreamer Android SDK architecture directory")
if(ANDROID AND FRAMELINK_BUILD_GST AND FRAMELINK_GST_ANDROID_ROOT)
    find_package(PkgConfig REQUIRED)
    set(_fl_saved_pc_libdir "$ENV{PKG_CONFIG_LIBDIR}")
    set(_fl_saved_pc_path "$ENV{PKG_CONFIG_PATH}")
    set(ENV{PKG_CONFIG_LIBDIR} "${FRAMELINK_GST_ANDROID_ROOT}/lib/pkgconfig")
    set(ENV{PKG_CONFIG_PATH} "")
    pkg_check_modules(FL_ANDROID_SESSION_GIO REQUIRED gio-2.0)
    pkg_check_modules(FL_ANDROID_GST REQUIRED gstreamer-1.0 gstreamer-base-1.0 gstreamer-video-1.0 gstreamer-app-1.0)
    if(FRAMELINK_BUILD_SAMPLES)
        pkg_check_modules(FL_ANDROID_AV REQUIRED gio-2.0 gstreamer-net-1.0)
    endif()
    # The decoder relay's stream source (videotestsrc ! x264enc ! h264parse);
    # the decode itself is NDK MediaCodec. Optional: without these plugins the
    # decoder relay test skips.
    set(ENV{PKG_CONFIG_LIBDIR} "${FRAMELINK_GST_ANDROID_ROOT}/lib/pkgconfig:${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/pkgconfig")
    pkg_check_modules(FL_ANDROID_DECODER_FIXTURE QUIET gstvideotestsrc gstx264 gstvideoparsersbad)
    # Decision 7's sink-hold tool links the GL sinks when the SDK has them.
    pkg_check_modules(FL_ANDROID_SINKHOLD_GL QUIET gstopengl gstautodetect)
    set(ENV{PKG_CONFIG_LIBDIR} "${_fl_saved_pc_libdir}")
    set(ENV{PKG_CONFIG_PATH} "${_fl_saved_pc_path}")
    add_library(gstframelink STATIC gst/gstframelink.cpp)
    # SDK paths stay in the build interface (see framelink_gst_session).
    foreach(_fl_dir ${FL_ANDROID_GST_INCLUDE_DIRS})
        target_include_directories(gstframelink PUBLIC $<BUILD_INTERFACE:${_fl_dir}>)
    endforeach()
    target_compile_options(gstframelink PRIVATE ${FL_ANDROID_GST_CFLAGS_OTHER})
    target_compile_definitions(gstframelink PRIVATE PACKAGE="framelink" PACKAGE_VERSION="${PROJECT_VERSION}")
    target_link_libraries(gstframelink PUBLIC framelink)
    foreach(_fl_flag ${FL_ANDROID_GST_STATIC_LDFLAGS})
        target_link_libraries(gstframelink PUBLIC $<BUILD_INTERFACE:${_fl_flag}>)
    endforeach()
    if(FRAMELINK_BUILD_TESTS)
        add_executable(fl_gst_nv12 test/fl_gst_nv12.cpp)
        target_link_libraries(fl_gst_nv12 PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a" ${FL_ANDROID_GST_STATIC_LDFLAGS})
        # Decision 7 (diagnostic, not a test; docs/m7/sink-hold).
        add_executable(fl_sink_hold test/fl_sink_hold.cpp)
        target_link_libraries(fl_sink_hold PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            ${FL_ANDROID_GST_STATIC_LDFLAGS} mediandk android)
        if(FL_ANDROID_SINKHOLD_GL_FOUND)
            add_executable(fl_sink_hold_gl test/fl_sink_hold.cpp)
            target_compile_definitions(fl_sink_hold_gl PRIVATE FL_SINK_HOLD_GL)
            target_link_libraries(fl_sink_hold_gl PRIVATE gstframelink
                "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
                "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
                ${FL_ANDROID_SINKHOLD_GL_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS} mediandk android)
        endif()
    endif()
endif()

if(FRAMELINK_BUILD_TESTS)
    add_executable(fl_reconnect_held test/fl_reconnect_held.cpp)
    target_link_libraries(fl_reconnect_held PRIVATE framelink)
    add_test(NAME reconnect_held COMMAND fl_reconnect_held)
    set_tests_properties(reconnect_held PROPERTIES TIMEOUT 20)
endif()

# Existing GStreamer transports carry the separate PCM track; no audio core ABI.
if(FRAMELINK_BUILD_SAMPLES AND FL_GST_FOUND AND NOT ANDROID)
    add_executable(framelink_av_session samples/av_session.cpp)
    if(WIN32)
        target_include_directories(framelink_av_session PRIVATE
            "${FL_GST_ROOT}/include/gstreamer-1.0" "${FL_GST_ROOT}/include/glib-2.0"
            "${FL_GST_ROOT}/lib/glib-2.0/include")
        target_link_directories(framelink_av_session PRIVATE "${FL_GST_ROOT}/lib")
        target_link_libraries(framelink_av_session PRIVATE gstreamer-1.0.lib gstapp-1.0.lib gobject-2.0.lib glib-2.0.lib)
    else()
        pkg_check_modules(FL_AV_APP REQUIRED IMPORTED_TARGET gstreamer-app-1.0)
        target_link_libraries(framelink_av_session PRIVATE PkgConfig::FL_GST PkgConfig::FL_AV_APP)
    endif()
    if(FRAMELINK_BUILD_TESTS)
        add_test(NAME gst_av_session COMMAND framelink_av_session $<TARGET_FILE:gstframelink>)
        add_test(NAME gst_av_faults COMMAND framelink_av_session $<TARGET_FILE:gstframelink> --faults)
        set_tests_properties(gst_av_session gst_av_faults PROPERTIES TIMEOUT 25)
    endif()
endif()

if(ANDROID AND FRAMELINK_BUILD_SAMPLES AND TARGET gstframelink)
    add_executable(framelink_av_session samples/av_session.cpp)
    target_link_libraries(framelink_av_session PRIVATE gstframelink
        "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
        "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
        "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
        "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgsttcp.a"
        ${FL_ANDROID_AV_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET fl_gst_nv12 AND NOT ANDROID)
    add_executable(fl_gst_timestamps test/fl_gst_timestamps.cpp)
    target_include_directories(fl_gst_timestamps PRIVATE include)
    get_target_property(_fl_test_includes fl_gst_nv12 INCLUDE_DIRECTORIES)
    if(_fl_test_includes)
        target_include_directories(fl_gst_timestamps PRIVATE ${_fl_test_includes})
    endif()
    get_target_property(_fl_test_dirs fl_gst_nv12 LINK_DIRECTORIES)
    if(_fl_test_dirs)
        target_link_directories(fl_gst_timestamps PRIVATE ${_fl_test_dirs})
    endif()
    get_target_property(_fl_test_libs fl_gst_nv12 LINK_LIBRARIES)
    target_link_libraries(fl_gst_timestamps PRIVATE ${_fl_test_libs})
    add_test(NAME gst_timestamp_contract COMMAND fl_gst_timestamps $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_timestamp_contract PROPERTIES TIMEOUT 25)
endif()

# M6 decision 13: framelinksrc's stable device-lost error, by test-only fence
# fault injection (POSIX fences; the Windows device paths are tested separately).
if(FRAMELINK_BUILD_TESTS AND TARGET fl_gst_timestamps AND UNIX)
    add_executable(fl_gst_device_lost test/fl_gst_device_lost.cpp)
    target_include_directories(fl_gst_device_lost PRIVATE include)
    if(_fl_test_includes)
        target_include_directories(fl_gst_device_lost PRIVATE ${_fl_test_includes})
    endif()
    if(_fl_test_dirs)
        target_link_directories(fl_gst_device_lost PRIVATE ${_fl_test_dirs})
    endif()
    target_link_libraries(fl_gst_device_lost PRIVATE ${_fl_test_libs})
    add_test(NAME gst_device_lost COMMAND fl_gst_device_lost $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_device_lost PROPERTIES TIMEOUT 20 ENVIRONMENT FRAMELINK_TEST_FAULTS=ready-error=3)
endif()

if(FRAMELINK_BUILD_TESTS AND NOT ANDROID)
    find_package(Python3 COMPONENTS Interpreter REQUIRED)
    add_executable(fl_session_peer test/fl_session_peer.cpp)
    target_link_libraries(fl_session_peer PRIVATE framelink)
    add_test(NAME session_contract_peers COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test/session_peers.py $<TARGET_FILE:fl_session_peer>)
    set_tests_properties(session_contract_peers PROPERTIES TIMEOUT 30)
endif()

# Independent desktop A/V peers. GDP PCM uses authenticated GIO streams.
if(FRAMELINK_BUILD_SAMPLES AND FL_GST_FOUND AND NOT ANDROID)
    foreach(_role producer consumer playback)
        if(_role STREQUAL "playback")
            add_library(framelink_av_playback STATIC samples/av_apps.cpp runtime/av_rendezvous.cpp runtime/av_auth.cpp samples/av_memory_agreement.cpp)
            target_compile_definitions(framelink_av_playback PRIVATE AV_PLAYBACK_LIBRARY=1)
            target_include_directories(framelink_av_playback PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/samples)
        else()
            add_executable(framelink_av_${_role} samples/av_apps.cpp runtime/av_rendezvous.cpp runtime/av_auth.cpp samples/av_memory_agreement.cpp)
        endif()
        target_link_libraries(framelink_av_${_role} PUBLIC framelink)
        if(WIN32)
            target_include_directories(framelink_av_${_role} PUBLIC
                "${FL_GST_ROOT}/include/gstreamer-1.0" "${FL_GST_ROOT}/include/glib-2.0"
                "${FL_GST_ROOT}/lib/glib-2.0/include")
            target_link_directories(framelink_av_${_role} PUBLIC "${FL_GST_ROOT}/lib")
            target_link_libraries(framelink_av_${_role} PUBLIC gstreamer-1.0.lib gstapp-1.0.lib gstvideo-1.0.lib gstaudio-1.0.lib gstbase-1.0.lib gio-2.0.lib gobject-2.0.lib glib-2.0.lib advapi32 bcrypt)
        else()
            pkg_check_modules(FL_AV_IO REQUIRED IMPORTED_TARGET gio-2.0 gstreamer-video-1.0 gstreamer-audio-1.0)
            target_link_libraries(framelink_av_${_role} PUBLIC PkgConfig::FL_GST PkgConfig::FL_AV_APP PkgConfig::FL_AV_IO)
        endif()
    endforeach()
    target_compile_definitions(framelink_av_producer PRIVATE AV_PRODUCER=1)
endif()

# Pure local control-plane gates; no GPU device or media sink required.
if(FRAMELINK_BUILD_TESTS)
    add_executable(fl_av_rendezvous test/test_av_rendezvous.cpp runtime/av_rendezvous.cpp)
    target_include_directories(fl_av_rendezvous PRIVATE samples)
    if(WIN32)
        target_link_libraries(fl_av_rendezvous PRIVATE advapi32 bcrypt)
    endif()
    add_test(NAME av_rendezvous COMMAND fl_av_rendezvous)
    set_tests_properties(av_rendezvous PROPERTIES TIMEOUT 30)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_producer)
    add_executable(fl_av_auth test/test_av_auth.cpp runtime/av_auth.cpp runtime/av_rendezvous.cpp)
    target_include_directories(fl_av_auth PRIVATE samples)
    if(WIN32)
        target_include_directories(fl_av_auth PRIVATE "${FL_GST_ROOT}/include/glib-2.0" "${FL_GST_ROOT}/lib/glib-2.0/include")
        target_link_directories(fl_av_auth PRIVATE "${FL_GST_ROOT}/lib")
        target_link_libraries(fl_av_auth PRIVATE gio-2.0.lib gobject-2.0.lib glib-2.0.lib advapi32 bcrypt)
    else()
        target_link_libraries(fl_av_auth PRIVATE PkgConfig::FL_AV_IO)
    endif()
    if(NOT WIN32)
        add_executable(fl_av_connected_fd test/test_av_connected_fd.cpp runtime/av_auth.cpp runtime/av_rendezvous.cpp)
        target_include_directories(fl_av_connected_fd PRIVATE samples include)
        target_link_libraries(fl_av_connected_fd PRIVATE PkgConfig::FL_AV_IO)
        add_test(NAME av_connected_fd COMMAND fl_av_connected_fd)
        set_tests_properties(av_connected_fd PROPERTIES TIMEOUT 15)
    endif()
    add_test(NAME av_auth COMMAND fl_av_auth)
    set_tests_properties(av_auth PROPERTIES TIMEOUT 30)
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_producer)
    add_test(NAME av_producer_help COMMAND framelink_av_producer --help)
    add_test(NAME av_consumer_help COMMAND framelink_av_consumer --help)
    if(Python3_Interpreter_FOUND)
        add_test(NAME m3_av_apps COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test/m3_apps.py
            --producer $<TARGET_FILE:framelink_av_producer> --consumer $<TARGET_FILE:framelink_av_consumer>
            --plugin $<TARGET_FILE:gstframelink>)
        set_tests_properties(m3_av_apps PROPERTIES TIMEOUT 180)
    endif()
endif()

# Real transport timing checks (GPU-backed FrameLink + GDP/TCP PCM).
# Not part of the hosted CPU-only whitelist; run on native hardware.
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_session)
    if(ANDROID)
        add_executable(fl_gst_timestamps test/fl_gst_timestamps.cpp)
        target_include_directories(fl_gst_timestamps PRIVATE include $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
        target_link_directories(fl_gst_timestamps PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_DIRECTORIES>)
        target_link_libraries(fl_gst_timestamps PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)
    endif()
    add_executable(fl_gst_pool_policy test/fl_gst_pool_policy.cpp)
    target_include_directories(fl_gst_pool_policy PRIVATE $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
    target_link_directories(fl_gst_pool_policy PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_DIRECTORIES>)
    target_link_libraries(fl_gst_pool_policy PRIVATE framelink $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)
    add_test(NAME gst_pool_policy COMMAND fl_gst_pool_policy $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_pool_policy PROPERTIES TIMEOUT 30)
    add_executable(fl_m4_transport_timing test/m4_transport_timing.cpp)
    target_include_directories(fl_m4_transport_timing PRIVATE $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
    target_link_directories(fl_m4_transport_timing PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_DIRECTORIES>)
    target_link_libraries(fl_m4_transport_timing PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)
    add_test(NAME m5a_transport_relay COMMAND fl_m4_transport_timing $<TARGET_FILE:gstframelink> --relay)
    add_test(NAME m5a_transport_relay_audio_leads COMMAND fl_m4_transport_timing $<TARGET_FILE:gstframelink> --relay --audio-leads)
    add_test(NAME m5a_transport_relay_sync_negative COMMAND fl_m4_transport_timing $<TARGET_FILE:gstframelink> --relay-sync-negative)
    set_tests_properties(m5a_transport_relay m5a_transport_relay_audio_leads m5a_transport_relay_sync_negative PROPERTIES TIMEOUT 30)
    add_test(NAME m4_transport_audio_lags COMMAND fl_m4_transport_timing $<TARGET_FILE:gstframelink>)
    add_test(NAME m4_transport_audio_leads COMMAND fl_m4_transport_timing $<TARGET_FILE:gstframelink> --audio-leads)
    add_test(NAME m4_transport_jitter_drift COMMAND fl_m4_transport_timing $<TARGET_FILE:gstframelink> --faults)
    add_test(NAME m4_transport_negative_retimestamps COMMAND fl_m4_transport_timing $<TARGET_FILE:gstframelink> --negative)
    set_tests_properties(m4_transport_audio_lags m4_transport_audio_leads m4_transport_jitter_drift m4_transport_negative_retimestamps PROPERTIES TIMEOUT 25)
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_playback)
    add_executable(fl_audio_alignment test/fl_audio_alignment.cpp)
    target_link_libraries(fl_audio_alignment PRIVATE framelink_av_playback)
    if(WIN32)
        target_link_libraries(fl_audio_alignment PRIVATE gstcheck-1.0.lib)
    else()
        pkg_check_modules(GST_ALIGNMENT_CHECK REQUIRED IMPORTED_TARGET gstreamer-check-1.0)
        target_link_libraries(fl_audio_alignment PRIVATE PkgConfig::GST_ALIGNMENT_CHECK)
    endif()
    add_test(NAME audio_alignment COMMAND fl_audio_alignment)
    set_tests_properties(audio_alignment PROPERTIES TIMEOUT 30)
    add_executable(fl_playback_recovery test/fl_playback_recovery.cpp)
    target_link_libraries(fl_playback_recovery PRIVATE framelink_av_playback)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_playback)
    add_executable(fl_av_offer_bounds test/fl_av_offer_bounds.cpp)
    target_link_libraries(fl_av_offer_bounds PRIVATE framelink_av_playback)
    add_test(NAME av_offer_bounds COMMAND fl_av_offer_bounds)
    if(Python3_Interpreter_FOUND)
        add_test(NAME m4_av_recovery COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/test/m4_recovery.py --build $<TARGET_FILE_DIR:fl_playback_recovery>)
        set_tests_properties(m4_av_recovery PROPERTIES TIMEOUT 90)
        add_test(NAME m5_finite_budget COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/test/m5_finite_budget.py --build $<TARGET_FILE_DIR:fl_playback_recovery>)
        set_tests_properties(m5_finite_budget PROPERTIES TIMEOUT 45)
    endif()
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_producer AND Python3_Interpreter_FOUND)
    add_test(NAME m4_authenticated_offsets COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test/m4_app_offsets.py
        $<TARGET_FILE:framelink_av_producer> $<TARGET_FILE:framelink_av_consumer>
        $<TARGET_FILE:gstframelink>)
    set_tests_properties(m4_authenticated_offsets PROPERTIES TIMEOUT 60)
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET fl_playback_recovery AND Python3_Interpreter_FOUND)
    add_test(NAME m4_source_drift COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test/m4_source_drift.py --build $<TARGET_FILE_DIR:fl_playback_recovery>)
    set_tests_properties(m4_source_drift PROPERTIES TIMEOUT 100)
endif()

# Optional PulseAudio mechanism probe, intentionally not an unconditional CTest:
# requires a dedicated/null sink and does not qualify physical output timing.
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_playback AND UNIX AND NOT ANDROID)
    add_executable(fl_m4_device_slaving test/m4_device_slaving.cpp)
    target_link_libraries(fl_m4_device_slaving PRIVATE framelink_av_playback)
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_playback)
    add_executable(fl_audio_segment test/fl_audio_segment.cpp)
    target_link_libraries(fl_audio_segment PRIVATE framelink_av_playback)
    add_test(NAME av_audio_segment COMMAND fl_audio_segment)
endif()

if(FRAMELINK_BUILD_TESTS AND WIN32)
    add_executable(fl_startup_win test/fl_startup_win.cpp)
    target_link_libraries(fl_startup_win PRIVATE framelink)
    add_test(NAME windows_endpoint_ready COMMAND fl_startup_win)
    set_tests_properties(windows_endpoint_ready PROPERTIES TIMEOUT 30)
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_producer AND Python3_Interpreter_FOUND)
    add_test(NAME m5_external_pipeline COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test/m5_external_pipeline.py
        --build $<TARGET_FILE_DIR:framelink_av_producer>)
    set_tests_properties(m5_external_pipeline PROPERTIES TIMEOUT 90 LABELS "gpu;integration")
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_playback AND TARGET gstframelink)
    add_executable(fl_gst_sink_stats test/fl_gst_sink_stats.cpp)
    target_link_libraries(fl_gst_sink_stats PRIVATE framelink_av_playback)
    add_test(NAME gst_sink_stats COMMAND fl_gst_sink_stats $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_sink_stats PROPERTIES TIMEOUT 15)
    add_executable(fl_gst_preconnect_slots test/fl_gst_preconnect_slots.cpp)
    target_link_libraries(fl_gst_preconnect_slots PRIVATE framelink_av_playback framelink)
    add_test(NAME gst_preconnect_slots COMMAND fl_gst_preconnect_slots $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_preconnect_slots PROPERTIES TIMEOUT 20 LABELS "gpu;integration")
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_producer AND TARGET gstframelink AND Python3_Interpreter_FOUND)
    add_test(NAME m5_startup COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test/m5_startup.py
        --build $<TARGET_FILE_DIR:framelink_av_producer>)
    set_tests_properties(m5_startup PROPERTIES TIMEOUT 130 LABELS "gpu;integration")
    add_test(NAME m5_preconnect COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test/m5_preconnect.py
        --build $<TARGET_FILE_DIR:framelink_av_producer>)
    set_tests_properties(m5_preconnect PROPERTIES TIMEOUT 150 LABELS "gpu;integration")
    add_test(NAME m5_consumer_drain COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test/m5_consumer_drain.py
        --build $<TARGET_FILE_DIR:framelink_av_producer>)
    set_tests_properties(m5_consumer_drain PROPERTIES TIMEOUT 180 LABELS "gpu;integration")
endif()

if(FRAMELINK_BUILD_TESTS AND Python3_Interpreter_FOUND)
    add_test(NAME frame_accounting_negative_controls COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test/test_frame_accounting.py)
    add_test(NAME renderer_identity_negative_controls COMMAND ${Python3_EXECUTABLE}
        ${CMAKE_CURRENT_SOURCE_DIR}/test/test_renderer_identity.py)
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_playback AND UNIX AND NOT ANDROID)
    add_executable(fl_broker_producer test/fl_broker_producer.cpp)
    target_link_libraries(fl_broker_producer PRIVATE framelink_av_playback framelink)
    add_dependencies(fl_broker_producer gstframelink)
    add_test(NAME broker_producer_stream COMMAND fl_broker_producer $<TARGET_FILE:gstframelink>)
    add_test(NAME broker_memory_extension COMMAND fl_broker_producer $<TARGET_FILE:gstframelink> memory)
    set_tests_properties(broker_memory_extension PROPERTIES TIMEOUT 45)
    set_tests_properties(broker_producer_stream PROPERTIES TIMEOUT 40)
endif()

if(ANDROID AND FRAMELINK_BUILD_TESTS AND TARGET framelink_av_session)
    add_executable(fl_gst_native_source_android test/fl_gst_native_source_android.cpp)
    target_include_directories(fl_gst_native_source_android PRIVATE $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
    target_link_libraries(fl_gst_native_source_android PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)
    add_executable(fl_gst_native_producer_android test/fl_gst_native_producer_android.cpp)
    target_include_directories(fl_gst_native_producer_android PRIVATE $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
    target_link_libraries(fl_gst_native_producer_android PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)

endif()

# Explicit opt-in memory agreement is distinct from the legacy A/V session wire.
if(FRAMELINK_BUILD_TESTS AND (TARGET framelink_av_playback OR TARGET fl_gst_native_source_android))
    add_executable(fl_av_memory_agreement test/test_av_memory_agreement.cpp samples/av_memory_agreement.cpp runtime/av_auth.cpp runtime/av_rendezvous.cpp)
    target_include_directories(fl_av_memory_agreement PRIVATE samples)
    if(ANDROID)
        target_link_libraries(fl_av_memory_agreement PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)
        target_include_directories(fl_av_memory_agreement PRIVATE $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
    else()
        target_link_libraries(fl_av_memory_agreement PRIVATE framelink_av_playback)
    endif()
    add_test(NAME av_memory_agreement COMMAND fl_av_memory_agreement)
    set_tests_properties(av_memory_agreement PROPERTIES TIMEOUT 20)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_av_playback AND TARGET PkgConfig::GBM)
    add_executable(fl_broker_memory_binding test/fl_broker_memory_binding.cpp)
    target_link_libraries(fl_broker_memory_binding PRIVATE framelink_av_playback PkgConfig::GBM PkgConfig::DRM)
    add_dependencies(fl_broker_memory_binding gstframelink)
    add_test(NAME broker_memory_binding COMMAND fl_broker_memory_binding $<TARGET_FILE:gstframelink>)
    set_tests_properties(broker_memory_binding PROPERTIES TIMEOUT 30)
endif()
if(FRAMELINK_BUILD_TESTS AND ANDROID AND TARGET framelink_av_session)
    add_executable(fl_ahb_memory_binding test/fl_ahb_memory_binding.cpp)
    target_include_directories(fl_ahb_memory_binding PRIVATE samples $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
    target_link_libraries(fl_ahb_memory_binding PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)
    add_test(NAME ahb_memory_binding COMMAND fl_ahb_memory_binding)
    set_tests_properties(ahb_memory_binding PROPERTIES TIMEOUT 15)
endif()
if(FRAMELINK_BUILD_TESTS AND WIN32 AND TARGET framelink_av_playback)
    add_executable(fl_d3d_memory_binding test/fl_d3d_memory_binding.cpp)
    target_link_libraries(fl_d3d_memory_binding PRIVATE framelink_av_playback d3d11 dxgi)
    add_test(NAME d3d_memory_binding COMMAND fl_d3d_memory_binding)
    set_tests_properties(d3d_memory_binding PROPERTIES TIMEOUT 20)
endif()
if(FRAMELINK_BUILD_TESTS AND (TARGET framelink_av_playback OR TARGET framelink_av_session))
    add_executable(fl_gst_policy_generation test/fl_gst_policy_generation.cpp)
    if(ANDROID)
        target_include_directories(fl_gst_policy_generation PRIVATE $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
        target_link_libraries(fl_gst_policy_generation PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)
    else()
        target_link_libraries(fl_gst_policy_generation PRIVATE framelink_av_playback)
    endif()
    add_dependencies(fl_gst_policy_generation gstframelink)
    add_test(NAME gst_policy_generation COMMAND fl_gst_policy_generation $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_policy_generation PROPERTIES TIMEOUT 20)
endif()
if(FRAMELINK_BUILD_SAMPLES AND FL_GST_D3D11_FOUND)
    foreach(example decoder_probe decode_producer decode_consumer)
        add_executable(fl_d3d_${example} samples/d3d_${example}.cpp)
        target_compile_definitions(fl_d3d_${example} PRIVATE GST_USE_UNSTABLE_API)
        target_include_directories(fl_d3d_${example} PRIVATE
            "${FL_GST_ROOT}/lib/gstreamer-1.0/include"
            "${FL_GST_ROOT}/include/gstreamer-1.0" "${FL_GST_ROOT}/include/glib-2.0"
            "${FL_GST_ROOT}/lib/glib-2.0/include")
        target_link_directories(fl_d3d_${example} PRIVATE "${FL_GST_ROOT}/lib")
        target_link_libraries(fl_d3d_${example} PRIVATE framelink gstreamer-1.0.lib
            gstapp-1.0.lib gstvideo-1.0.lib gstd3d11-1.0.lib gobject-2.0.lib
            glib-2.0.lib dxgi user32)
    endforeach()
endif()
if(FRAMELINK_BUILD_TESTS AND UNIX AND NOT ANDROID AND TARGET fl_external_pool_linux)
    add_executable(fl_native_relay_linux test/fl_native_relay_linux.cpp)
    target_link_libraries(fl_native_relay_linux PRIVATE framelink PkgConfig::GBM PkgConfig::DRM)
    add_test(NAME native_relay_linux COMMAND fl_native_relay_linux)
    set_tests_properties(native_relay_linux PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
endif()
if(FRAMELINK_BUILD_TESTS AND WIN32)
    add_executable(fl_native_relay_win test/fl_native_relay_win.cpp)
    target_link_libraries(fl_native_relay_win PRIVATE framelink d3d11 dxgi)
    add_test(NAME native_relay_win COMMAND fl_native_relay_win)
    set_tests_properties(native_relay_win PROPERTIES TIMEOUT 20)
endif()
if(FRAMELINK_BUILD_TESTS AND ANDROID)
    add_executable(fl_native_relay_android test/fl_native_relay_android.cpp)
    target_link_libraries(fl_native_relay_android PRIVATE framelink dl)
    add_test(NAME native_relay_android COMMAND fl_native_relay_android)
    set_tests_properties(native_relay_android PROPERTIES TIMEOUT 20 SKIP_RETURN_CODE 77)
endif()

if(FRAMELINK_BUILD_TESTS)
    add_test(NAME trace_details COMMAND fl_trace_test details)
    set_tests_properties(trace_details PROPERTIES ENVIRONMENT
        "FRAMELINK_TRACE=${CMAKE_CURRENT_BINARY_DIR}/trace-details;FRAMELINK_TRACE_EVENTS=16")
    add_executable(fl_trace_compiled_out test/fl_trace_test.cpp)
    target_include_directories(fl_trace_compiled_out PRIVATE include)
    target_compile_definitions(fl_trace_compiled_out PRIVATE FL_TRACE_COMPILED_OUT)
    if(UNIX AND NOT ANDROID)
        target_link_libraries(fl_trace_compiled_out PRIVATE pthread)
    endif()
    add_test(NAME trace_compiled_out COMMAND fl_trace_compiled_out)
    set_tests_properties(trace_compiled_out PROPERTIES ENVIRONMENT "FRAMELINK_TRACE=${CMAKE_CURRENT_BINARY_DIR}/must-not-exist")
endif()

if(TARGET fl_av_memory_agreement)
    add_executable(fl_av_memory_adversarial test/test_av_memory_adversarial.cpp samples/av_memory_agreement.cpp runtime/av_auth.cpp runtime/av_rendezvous.cpp)
    target_include_directories(fl_av_memory_adversarial PRIVATE samples)
    if(ANDROID)
        target_include_directories(fl_av_memory_adversarial PRIVATE $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
        target_link_libraries(fl_av_memory_adversarial PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)
    else()
        target_link_libraries(fl_av_memory_adversarial PRIVATE framelink_av_playback)
    endif()
    add_test(NAME av_memory_adversarial COMMAND fl_av_memory_adversarial)
    set_tests_properties(av_memory_adversarial PROPERTIES TIMEOUT 30)
endif()

if(FRAMELINK_BUILD_TESTS AND WIN32)
    add_executable(fl_native_relay_process_win test/fl_native_relay_process_win.cpp)
    target_link_libraries(fl_native_relay_process_win PRIVATE framelink d3d11 dxgi)
    add_test(NAME native_relay_process_win COMMAND fl_native_relay_process_win)
    set_tests_properties(native_relay_process_win PROPERTIES TIMEOUT 30)
endif()

if(FRAMELINK_BUILD_TESTS AND ANDROID)
    add_executable(fl_native_relay_process_android test/fl_native_relay_process_egl.cpp)
    target_link_libraries(fl_native_relay_process_android PRIVATE framelink EGL GLESv2 dl)
    add_test(NAME native_relay_process_android COMMAND fl_native_relay_process_android)
    set_tests_properties(native_relay_process_android PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)
endif()

if(FRAMELINK_BUILD_TESTS AND UNIX AND NOT ANDROID AND TARGET PkgConfig::LEASE_EGL AND TARGET PkgConfig::GBM)
    add_executable(fl_native_relay_process_linux test/fl_native_relay_process_egl.cpp)
    target_link_libraries(fl_native_relay_process_linux PRIVATE framelink PkgConfig::LEASE_EGL PkgConfig::GBM PkgConfig::DRM dl)
    add_test(NAME native_relay_process_linux COMMAND fl_native_relay_process_linux)
    set_tests_properties(native_relay_process_linux PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77)
endif()

if(TARGET fl_broker_producer)
    add_test(NAME broker_video_factory COMMAND fl_broker_producer $<TARGET_FILE:gstframelink> factory)
    set_tests_properties(broker_video_factory PROPERTIES TIMEOUT 30)
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET fl_native_relay_process_linux)
    add_executable(fl_native_boundary_benchmark test/fl_native_boundary_benchmark.cpp)
    target_include_directories(fl_native_boundary_benchmark PRIVATE src ${DRM_INCLUDE_DIRS} ${GBM_INCLUDE_DIRS})
    target_link_libraries(fl_native_boundary_benchmark PRIVATE framelink PkgConfig::GBM PkgConfig::DRM EGL GLESv2 dl)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET fl_native_relay_process_android)
    add_executable(fl_native_boundary_benchmark test/fl_native_boundary_benchmark.cpp)
    target_include_directories(fl_native_boundary_benchmark PRIVATE src)
    target_link_libraries(fl_native_boundary_benchmark PRIVATE framelink EGL GLESv2 dl)
endif()

if(FRAMELINK_BUILD_TESTS AND WIN32)
  add_executable(fl_native_boundary_benchmark_win test/fl_native_boundary_benchmark_win.cpp)
  target_include_directories(fl_native_boundary_benchmark_win PRIVATE src)
  target_link_libraries(fl_native_boundary_benchmark_win PRIVATE framelink d3d11 dxgi psapi)
endif()

if(TARGET framelink_av_session)
  foreach(_bench fl_native_boundary_benchmark fl_native_boundary_benchmark_win)
    if(TARGET ${_bench})
      target_compile_definitions(${_bench} PRIVATE FL_BENCH_GST=1)
      target_include_directories(${_bench} PRIVATE $<TARGET_PROPERTY:framelink_av_session,INCLUDE_DIRECTORIES>)
      target_link_directories(${_bench} PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_DIRECTORIES>)
      target_link_libraries(${_bench} PRIVATE $<TARGET_PROPERTY:framelink_av_session,LINK_LIBRARIES>)
    endif()
  endforeach()
endif()

if(FRAMELINK_BUILD_TESTS AND Python3_Interpreter_FOUND AND NOT ANDROID)
  add_test(NAME local_native_bench_analyzer COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_local_native_bench.py)
  add_test(NAME boundary_av_analyzer COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_boundary_av_analyzer.py)
  set_tests_properties(boundary_av_analyzer PROPERTIES TIMEOUT 15)
  add_test(NAME relay_trace_checker COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_relay_trace.py)
  set_tests_properties(relay_trace_checker PROPERTIES TIMEOUT 15)
endif()

# Reusable typed session context: public elements must not depend on sample apps.
if(TARGET gstframelink)
    if(ANDROID)
        add_library(framelink_gst_session STATIC gst/framelink_session_context.cpp gst/framelink_session_transport.cpp runtime/av_auth.cpp runtime/av_rendezvous.cpp)
        target_compile_definitions(framelink_gst_session PUBLIC FL_GST_SESSION_STATIC)
        # SDK paths stay in the build interface; an installed consumer links
        # GStreamer for Android itself (docs/INSTALL.md).
        foreach(_fl_dir ${FL_ANDROID_GST_INCLUDE_DIRS} ${FL_ANDROID_SESSION_GIO_INCLUDE_DIRS})
            target_include_directories(framelink_gst_session PUBLIC $<BUILD_INTERFACE:${_fl_dir}>)
        endforeach()
        target_compile_options(framelink_gst_session PRIVATE ${FL_ANDROID_GST_CFLAGS_OTHER})
        target_link_libraries(framelink_gst_session PUBLIC framelink)
        foreach(_fl_flag ${FL_ANDROID_GST_STATIC_LDFLAGS} ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS})
            target_link_libraries(framelink_gst_session PUBLIC $<BUILD_INTERFACE:${_fl_flag}>)
        endforeach()
    else()
        add_library(framelink_gst_session SHARED gst/framelink_session_context.cpp gst/framelink_session_transport.cpp runtime/av_auth.cpp runtime/av_rendezvous.cpp)
        target_link_libraries(framelink_gst_session PUBLIC framelink)
        if(WIN32)
            # The GStreamer root stays in the build interface; an installed
            # package finds GStreamer again (framelink::gstreamer, see
            # cmake/framelinkConfig.cmake.in).
            target_include_directories(framelink_gst_session PUBLIC
                "$<BUILD_INTERFACE:${FL_GST_ROOT}/include/gstreamer-1.0>"
                "$<BUILD_INTERFACE:${FL_GST_ROOT}/include/glib-2.0>"
                "$<BUILD_INTERFACE:${FL_GST_ROOT}/lib/glib-2.0/include>")
            target_link_directories(framelink_gst_session PUBLIC "$<BUILD_INTERFACE:${FL_GST_ROOT}/lib>")
            foreach(_fl_lib gstreamer-1.0.lib gobject-2.0.lib glib-2.0.lib gio-2.0.lib)
                target_link_libraries(framelink_gst_session PUBLIC $<BUILD_INTERFACE:${_fl_lib}>)
            endforeach()
            target_link_libraries(framelink_gst_session PUBLIC $<INSTALL_INTERFACE:framelink::gstreamer> advapi32 bcrypt)
        else()
            pkg_check_modules(FL_SESSION_GIO REQUIRED IMPORTED_TARGET gio-2.0)
            target_link_libraries(framelink_gst_session PUBLIC PkgConfig::FL_GST PkgConfig::FL_SESSION_GIO)
            # FAR5 relay pool transfer names the render node (src/fl_render_node.h).
            target_link_libraries(framelink_gst_session PRIVATE PkgConfig::GBM)
        endif()
    endif()
    target_include_directories(framelink_gst_session PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/gst>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}/framelink>)
    set_target_properties(framelink_gst_session PROPERTIES EXPORT_NAME gst_session)
    if(NOT ANDROID)
        set_target_properties(framelink_gst_session PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION ${PROJECT_VERSION_MAJOR})
    endif()
    if(FRAMELINK_BUILD_TESTS)
        add_executable(fl_gst_session_transport test/fl_gst_session_transport.cpp runtime/av_auth.cpp runtime/av_rendezvous.cpp)
        target_link_libraries(fl_gst_session_transport PRIVATE framelink_gst_session)
        add_test(NAME gst_session_transport COMMAND fl_gst_session_transport)
        set_tests_properties(gst_session_transport PROPERTIES TIMEOUT 15)
        add_executable(fl_gst_session_epoch_c_api test/fl_gst_session_epoch_c_api.c)
        set_target_properties(fl_gst_session_epoch_c_api PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
        target_link_libraries(fl_gst_session_epoch_c_api PRIVATE framelink_gst_session)
        add_test(NAME gst_session_epoch_c_api COMMAND fl_gst_session_epoch_c_api)
        set_tests_properties(gst_session_epoch_c_api PROPERTIES TIMEOUT 15)
        if(WIN32)
            add_executable(fl_gst_shared_cpu_session_win test/fl_gst_shared_cpu_session_win.cpp)
            target_link_libraries(fl_gst_shared_cpu_session_win PRIVATE framelink_gst_session)
            add_test(NAME gst_shared_cpu_session_win COMMAND fl_gst_shared_cpu_session_win)
            set_tests_properties(gst_shared_cpu_session_win PROPERTIES TIMEOUT 30)
        else()
            add_executable(fl_gst_shared_cpu_session test/fl_gst_shared_cpu_session.cpp)
            target_link_libraries(fl_gst_shared_cpu_session PRIVATE framelink_gst_session)
            add_test(NAME gst_shared_cpu_session COMMAND fl_gst_shared_cpu_session)
            set_tests_properties(gst_shared_cpu_session PROPERTIES TIMEOUT 15)
        endif()
        add_executable(fl_gst_session_context test/fl_gst_session_context.cpp)
        target_link_libraries(fl_gst_session_context PRIVATE framelink_gst_session)
        add_test(NAME gst_session_context COMMAND fl_gst_session_context)
        set_tests_properties(gst_session_context PROPERTIES TIMEOUT 10)
    endif()
endif()

if(TARGET framelink_gst_session)
    target_sources(gstframelink PRIVATE gst/gstframelinkaudio.cpp gst/gstframelinkaudiosrc.cpp gst/fl_gst_audio_startup.cpp gst/gstframelinkavsink.cpp gst/gstframelinkavsrc.cpp)
    target_link_libraries(gstframelink PRIVATE framelink_gst_session)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session)
    add_executable(fl_gst_audio_sink test/fl_gst_audio_sink.cpp)
    target_link_libraries(fl_gst_audio_sink PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_audio_sink PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_audio_sink PRIVATE gstapp-1.0.lib)
    else()
        target_link_libraries(fl_gst_audio_sink PRIVATE PkgConfig::FL_GST_APP)
    endif()
    add_dependencies(fl_gst_audio_sink gstframelink)
    add_test(NAME gst_audio_sink COMMAND fl_gst_audio_sink $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_audio_sink PROPERTIES TIMEOUT 20)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session)
    add_executable(fl_gst_audio_source test/fl_gst_audio_source.cpp)
    target_link_libraries(fl_gst_audio_source PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_audio_source PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_audio_source PRIVATE gstapp-1.0.lib)
    else()
        target_link_libraries(fl_gst_audio_source PRIVATE PkgConfig::FL_GST_APP)
    endif()
    add_dependencies(fl_gst_audio_source gstframelink)
    add_test(NAME gst_audio_source COMMAND fl_gst_audio_source $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_audio_source PROPERTIES TIMEOUT 20)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session)
    add_executable(fl_gst_shared_cpu_source test/fl_gst_shared_cpu_source.cpp)
    target_link_libraries(fl_gst_shared_cpu_source PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_shared_cpu_source PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_shared_cpu_source PRIVATE gstapp-1.0.lib gstvideo-1.0.lib)
    else()
        target_link_libraries(fl_gst_shared_cpu_source PRIVATE PkgConfig::FL_GST_APP)
    endif()
    add_dependencies(fl_gst_shared_cpu_source gstframelink)
    add_test(NAME gst_shared_cpu_source COMMAND fl_gst_shared_cpu_source $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_shared_cpu_source PROPERTIES TIMEOUT 20)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session)
    add_executable(fl_gst_shared_cpu_roundtrip test/fl_gst_shared_cpu_roundtrip.cpp)
    target_link_libraries(fl_gst_shared_cpu_roundtrip PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_shared_cpu_roundtrip PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_shared_cpu_roundtrip PRIVATE gstapp-1.0.lib gstvideo-1.0.lib)
    else()
        target_link_libraries(fl_gst_shared_cpu_roundtrip PRIVATE PkgConfig::FL_GST_APP)
    endif()
    add_dependencies(fl_gst_shared_cpu_roundtrip gstframelink)
    add_test(NAME gst_shared_cpu_roundtrip COMMAND fl_gst_shared_cpu_roundtrip $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_shared_cpu_roundtrip PROPERTIES TIMEOUT 20)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session)
    add_executable(fl_gst_shared_cpu_av test/fl_gst_shared_cpu_av.cpp)
    target_link_libraries(fl_gst_shared_cpu_av PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_shared_cpu_av PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_shared_cpu_av PRIVATE gstapp-1.0.lib gstvideo-1.0.lib)
    else()
        target_link_libraries(fl_gst_shared_cpu_av PRIVATE PkgConfig::FL_GST_APP)
    endif()
    add_dependencies(fl_gst_shared_cpu_av gstframelink)
    add_test(NAME gst_shared_cpu_av COMMAND fl_gst_shared_cpu_av $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_shared_cpu_av PROPERTIES TIMEOUT 20)
endif()
# M6.9: native producer allocations in coordinated A/V sessions (DMA-BUF on
# Linux, AHardwareBuffer on Android); one source, one test per platform.
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session AND UNIX)
    if(ANDROID)
        add_executable(fl_gst_native_av_android test/fl_gst_native_av_session.cpp)
        target_link_libraries(fl_gst_native_av_android PRIVATE framelink_gst_session gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
        add_test(NAME gst_native_av_android COMMAND fl_gst_native_av_android)
        # Shared relay tests on Android (docs/m6/android-native-relay): the same
        # list as Windows and Linux. argv[1] is a placeholder: the plugin is
        # linked statically.
        add_executable(fl_gst_native_relay test/fl_gst_native_relay.cpp)
        target_link_libraries(fl_gst_native_relay PRIVATE framelink_gst_session gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS} dl)
        # The decoder relay: NDK MediaCodec decodes into an AImageReader, and
        # GLES renders the frame into the reservation's AHardwareBuffer.
        # Paced FAR4 -> FAR5 rate harness; the same source as the Windows and
        # Linux ones. Run on the device by tools/run_local_native_rate_cells.py --adb.
        add_executable(fl_gst_local_native_bench_android test/fl_gst_local_native_bench.cpp)
        target_link_libraries(fl_gst_local_native_bench_android PRIVATE framelink_gst_session gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS} dl)
        if(FL_ANDROID_DECODER_FIXTURE_FOUND)
            target_link_libraries(fl_gst_native_relay PRIVATE ${FL_ANDROID_DECODER_FIXTURE_STATIC_LDFLAGS}
                mediandk android EGL GLESv3)
            target_compile_definitions(fl_gst_native_relay PRIVATE FL_RELAY_AMC_DECODER)
        endif()
        foreach(_pair local_session|relay-local-session local_source_control|relay-local-source-control
                      video_event_controls|video-relay-event-controls supervisor_controls|relay-supervisor-controls
                      local_process|relay-local-process local_pool_failures|relay-local-pool-failures
                      local_three_process|relay-local-three-process local_three_process_av|relay-three-local-av
                      local_replacement|relay-local-replacement local_recovery|relay-local-recovery
                      local_bin|relay-local-bin local_bin_negatives|relay-local-bin-negatives
                      setup_negatives|relay-setup-negatives
                      local_bin_pause|relay-local-bin-pause local_bin_paused_cancel|relay-local-bin-paused-cancel
                      bin|bin-relay lease|lease-relay bin_cancel|bin-relay-cancel bin_events|bin-relay-events
                      bin_supervised_downstream|bin-relay-supervised-downstream
                      bin_supervised_upstream|bin-relay-supervised-upstream
                      pool_lifetime|relay-pool-lifetime authenticated_pool|relay-authenticated-pool
                      local_pool|relay-local-pool local_cancel_downstream|relay-local-cancel-downstream
                      local_cancel_upstream|relay-local-cancel-upstream local_events|relay-local-events
                      pool_controls|relay-pool-controls
                      av|relay-av-diagnostic process|relay-process-diagnostic
                      reservation|relay-reservation-diagnostic death|relay-death-diagnostic
                      downstream_death|relay-downstream-death-diagnostic cancel|relay-cancel-diagnostic
                      automatic_negative|automatic-relay-negative decoder|relay-decoder-diagnostic)
            string(REPLACE "|" ";" _parts "${_pair}")
            list(GET _parts 0 _name)
            list(GET _parts 1 _flag)
            add_test(NAME gst_relay_${_name}_android COMMAND fl_gst_native_relay static --${_flag})
            set_tests_properties(gst_relay_${_name}_android PROPERTIES TIMEOUT 30 SKIP_RETURN_CODE 77 LABELS "gpu")
        endforeach()
        set_tests_properties(gst_native_av_android PROPERTIES TIMEOUT 60 LABELS "gpu" SKIP_RETURN_CODE 77)
    else()
        add_executable(fl_gst_native_av_linux test/fl_gst_native_av_session.cpp)
        target_link_libraries(fl_gst_native_av_linux PRIVATE framelink_gst_session PkgConfig::FL_GST_APP PkgConfig::FL_GST_ALLOCATORS)
        add_dependencies(fl_gst_native_av_linux gstframelink)
        if(FL_READBACK_EGL_FOUND)
            target_compile_definitions(fl_gst_native_av_linux PRIVATE FL_TEST_EGL_READBACK=1)
        endif()
        add_test(NAME gst_native_av_linux COMMAND fl_gst_native_av_linux $<TARGET_FILE:gstframelink>)
        set_tests_properties(gst_native_av_linux PROPERTIES TIMEOUT 60 LABELS "gpu")
        # Shared native relay tests; Windows registers the same modes as _win.
        add_executable(fl_gst_native_relay test/fl_gst_native_relay.cpp)
        target_link_libraries(fl_gst_native_relay PRIVATE framelink_gst_session PkgConfig::FL_GST_APP PkgConfig::FL_GST_ALLOCATORS PkgConfig::GBM PkgConfig::DRM)
        # The decoder relay (NVDEC -> GStreamer GL -> CUDA-EGL copy into the
        # reservation) needs GStreamer GL; libcuda is opened at run time.
        pkg_check_modules(FL_RELAY_GL QUIET IMPORTED_TARGET gstreamer-gl-1.0 gstreamer-gl-egl-1.0)
        if(FL_RELAY_GL_FOUND)
            target_link_libraries(fl_gst_native_relay PRIVATE PkgConfig::FL_RELAY_GL ${CMAKE_DL_LIBS})
            target_compile_definitions(fl_gst_native_relay PRIVATE FL_RELAY_GL_DECODER)
        endif()
        add_dependencies(fl_gst_native_relay gstframelink)
        fl_add_native_relay_tests(linux)
        if(TARGET fl_vulkan_headers)
            # Paced FAR4 -> FAR5 rate harness; same source as fl_gst_local_native_bench_win.
            add_executable(fl_gst_local_native_bench_linux test/fl_gst_local_native_bench.cpp)
            # The receiver verifies through a Vulkan GPU copy (framelink_vulkan.h);
            # the loader is opened at run time.
            target_link_libraries(fl_gst_local_native_bench_linux PRIVATE framelink_gst_session PkgConfig::FL_GST_APP PkgConfig::FL_GST_ALLOCATORS fl_vulkan_headers pthread ${CMAKE_DL_LIBS})
            add_dependencies(fl_gst_local_native_bench_linux gstframelink)
        endif()
    endif()
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session AND NOT WIN32)
    add_executable(fl_gst_shared_cpu_events test/fl_gst_shared_cpu_events.cpp)
    target_link_libraries(fl_gst_shared_cpu_events PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_shared_cpu_events PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_shared_cpu_events PRIVATE gstapp-1.0.lib)
    else()
        target_link_libraries(fl_gst_shared_cpu_events PRIVATE PkgConfig::FL_GST_APP)
    endif()
    add_dependencies(fl_gst_shared_cpu_events gstframelink)
    add_test(NAME gst_shared_cpu_events COMMAND fl_gst_shared_cpu_events $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_shared_cpu_events PROPERTIES TIMEOUT 20)
endif()
if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session)
    add_executable(fl_gst_av_timeline test/fl_gst_av_timeline.cpp)
    target_link_libraries(fl_gst_av_timeline PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_av_timeline PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_av_timeline PRIVATE gstapp-1.0.lib)
    else()
        target_link_libraries(fl_gst_av_timeline PRIVATE PkgConfig::FL_GST_APP)
    endif()
    add_dependencies(fl_gst_av_timeline gstframelink)
    add_test(NAME gst_av_timeline COMMAND fl_gst_av_timeline $<TARGET_FILE:gstframelink>)
    add_executable(fl_gst_av_validation test/fl_gst_av_validation.cpp)
    target_link_libraries(fl_gst_av_validation PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_av_validation PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstcheck-1.0.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstvideo-1.0.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_av_validation PRIVATE gstapp-1.0.lib gstcheck-1.0.lib gstvideo-1.0.lib)
    else()
        pkg_check_modules(FL_GST_VALIDATION_CHECK REQUIRED IMPORTED_TARGET gstreamer-check-1.0 gstreamer-video-1.0)
        target_link_libraries(fl_gst_av_validation PRIVATE PkgConfig::FL_GST_APP PkgConfig::FL_GST_VALIDATION_CHECK)
    endif()
    add_dependencies(fl_gst_av_validation gstframelink)
    add_test(NAME gst_av_validation COMMAND fl_gst_av_validation $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_av_validation PROPERTIES TIMEOUT 90)
    add_executable(fl_gst_av_bin test/fl_gst_av_bin.cpp)
    target_link_libraries(fl_gst_av_bin PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_av_bin PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstvideotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstaudiotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstaudio-1.0.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstcheck-1.0.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_av_bin PRIVATE gstapp-1.0.lib gstcheck-1.0.lib)
    else()
        target_link_libraries(fl_gst_av_bin PRIVATE PkgConfig::FL_GST_APP PkgConfig::FL_GST_VALIDATION_CHECK)
    endif()
    add_dependencies(fl_gst_av_bin gstframelink)
    add_test(NAME gst_av_bin COMMAND fl_gst_av_bin $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_av_bin PROPERTIES TIMEOUT 120)
    add_executable(fl_gst_av_src_bin test/fl_gst_av_src_bin.cpp)
    target_link_libraries(fl_gst_av_src_bin PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_av_src_bin PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstvideotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstaudiotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstaudio-1.0.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstcheck-1.0.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_av_src_bin PRIVATE gstapp-1.0.lib gstcheck-1.0.lib)
    else()
        target_link_libraries(fl_gst_av_src_bin PRIVATE PkgConfig::FL_GST_APP PkgConfig::FL_GST_VALIDATION_CHECK)
    endif()
    add_dependencies(fl_gst_av_src_bin gstframelink)
    if(FL_READBACK_EGL_FOUND)  # the plugin has the EGL staging adapter
        target_compile_definitions(fl_gst_av_src_bin PRIVATE FL_TEST_EGL_READBACK=1)
    endif()
    add_test(NAME gst_av_src_bin COMMAND fl_gst_av_src_bin $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_av_src_bin PROPERTIES TIMEOUT 150)
    add_executable(fl_gst_av_parity test/fl_gst_av_parity.cpp)
    target_link_libraries(fl_gst_av_parity PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_av_parity PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstvideotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstaudiotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstaudio-1.0.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstcheck-1.0.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_av_parity PRIVATE gstapp-1.0.lib gstcheck-1.0.lib)
    else()
        target_link_libraries(fl_gst_av_parity PRIVATE PkgConfig::FL_GST_APP PkgConfig::FL_GST_VALIDATION_CHECK)
    endif()
    add_dependencies(fl_gst_av_parity gstframelink)
    add_test(NAME gst_av_parity COMMAND fl_gst_av_parity $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_av_parity PROPERTIES TIMEOUT 300)
    add_executable(fl_gst_av_qualification test/fl_gst_av_qualification.cpp)
    target_link_libraries(fl_gst_av_qualification PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_av_qualification PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstvideotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstaudiotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstaudio-1.0.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstcheck-1.0.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_av_qualification PRIVATE gstapp-1.0.lib gstcheck-1.0.lib)
    else()
        target_link_libraries(fl_gst_av_qualification PRIVATE PkgConfig::FL_GST_APP PkgConfig::FL_GST_VALIDATION_CHECK)
    endif()
    add_dependencies(fl_gst_av_qualification gstframelink)
    add_test(NAME gst_av_qualification COMMAND fl_gst_av_qualification $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_av_qualification PROPERTIES TIMEOUT 300)
    # M6 session benchmark (baselines/soaks); the smoke test keeps it runnable.
    add_executable(fl_gst_av_bench test/fl_gst_av_bench.cpp)
    target_link_libraries(fl_gst_av_bench PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_av_bench PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstvideotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstaudiotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstaudio-1.0.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_av_bench PRIVATE gstapp-1.0.lib)
    else()
        target_link_libraries(fl_gst_av_bench PRIVATE PkgConfig::FL_GST_APP)
        # M6.8c: the GPU-staged readback receiver (--gpu-readback) needs the
        # plugin's EGL staging and a DMA-BUF native producer.
        if(FL_READBACK_EGL_FOUND AND TARGET PkgConfig::FL_GST_ALLOCATORS)
            target_link_libraries(fl_gst_av_bench PRIVATE PkgConfig::FL_GST_ALLOCATORS)
            target_compile_definitions(fl_gst_av_bench PRIVATE FL_BENCH_GPU_READBACK=1)
            add_test(NAME gst_av_bench_gpu_readback
                COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
                --gpu-readback --seconds 6 --size 160x90 --fps 30 --format BGRA
                --latency-ms 0 --transport-only --no-output-preroll --pool 2 --video-queue 1
                --out ${CMAKE_CURRENT_BINARY_DIR} --label bench-gpu-readback)
            set_tests_properties(gst_av_bench_gpu_readback PROPERTIES TIMEOUT 120 LABELS "gpu" SKIP_RETURN_CODE 77)
        endif()
    endif()
    add_dependencies(fl_gst_av_bench gstframelink)
    add_test(NAME gst_av_bench_smoke COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink> --seconds 6 --size 160x90 --out ${CMAKE_CURRENT_BINARY_DIR} --label bench-smoke)
    set_tests_properties(gst_av_bench_smoke PROPERTIES TIMEOUT 120)
    # M6.4 at-rate fault harness (docs/m6/fault-coverage/at-rate): endpoint
    # death and a consumer stall on the small CPU cell, each against its
    # declared outcome.
    set(FL_BENCH_FAULT_ARGS --seconds 6 --size 160x90 --fps 30 --format RGBA --latency-ms 0
        --transport-only --no-output-preroll --pool 2 --video-queue 1 --output-queue-buffers 1
        --out ${CMAKE_CURRENT_BINARY_DIR})
    add_test(NAME gst_av_bench_fault_producer_kill COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
        ${FL_BENCH_FAULT_ARGS} --fault producer-kill --fault-at-s 3 --label bench-fault-producer-kill)
    add_test(NAME gst_av_bench_fault_consumer_kill COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
        ${FL_BENCH_FAULT_ARGS} --fault consumer-kill --fault-at-s 3 --label bench-fault-consumer-kill)
    # Decision 16 (A3): the coordinated producer is bounded by the unread queue,
    # so a stalled consumer makes it wait, then drop and count (D2 B), as on the
    # native path; before, the copy path replaced the unread frame (fatal).
    add_test(NAME gst_av_bench_fault_consumer_stall COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
        ${FL_BENCH_FAULT_ARGS} --fault consumer-stall --fault-frame 90 --fault-ms 300
        --fault-expect counted-drop --label bench-fault-consumer-stall)
    # Audio underrun at the producer: unsignalled (refused) and signalled with
    # GAP + DISCONT (explicit, exact loss). Timing-bound cases stay out of CTest.
    add_test(NAME gst_av_bench_fault_audio_drop COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
        ${FL_BENCH_FAULT_ARGS} --fault audio-drop --fault-frame 300 --fault-ms 50
        --fault-expect explicit-failure --label bench-fault-audio-drop)
    add_test(NAME gst_av_bench_fault_audio_gap COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
        ${FL_BENCH_FAULT_ARGS} --fault audio-gap --fault-frame 300 --fault-ms 50
        --fault-expect gap-visible --label bench-fault-audio-gap)
    set_tests_properties(gst_av_bench_fault_producer_kill gst_av_bench_fault_consumer_kill
        gst_av_bench_fault_consumer_stall gst_av_bench_fault_audio_drop gst_av_bench_fault_audio_gap
        PROPERTIES TIMEOUT 120)
    # D2 option B: a native receiver's stall makes the producer drop for a full
    # ring; the consumer must see those drops as a GAP (mid-stream and just
    # before EOS). Native receivers are Linux and Android here; Windows follows
    # with its requalification.
    if(NOT WIN32)
        add_test(NAME gst_av_bench_fault_consumer_stall_native COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
            ${FL_BENCH_FAULT_ARGS} --native --fault consumer-stall --fault-frame 90 --fault-ms 300
            --fault-expect counted-drop --label bench-fault-consumer-stall-native)
        add_test(NAME gst_av_bench_fault_consumer_stall_native_tail COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
            ${FL_BENCH_FAULT_ARGS} --native --fault consumer-stall --fault-frame 175 --fault-ms 400
            --fault-expect counted-drop --label bench-fault-consumer-stall-native-tail)
        set_tests_properties(gst_av_bench_fault_consumer_stall_native gst_av_bench_fault_consumer_stall_native_tail
            PROPERTIES TIMEOUT 120 SKIP_REGULAR_EXPRESSION "SKIP native consumer memory")
    endif()
    # Malformed metadata on one producer buffer, each refused explicitly.
    foreach(case video-no-pts video-stale-meta audio-no-pts audio-misaligned)
        if(case MATCHES "^video")
            set(frame 90)
        else()
            set(frame 300)
        endif()
        add_test(NAME gst_av_bench_fault_${case} COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
            ${FL_BENCH_FAULT_ARGS} --fault ${case} --fault-frame ${frame}
            --fault-expect explicit-failure --label bench-fault-${case})
        set_tests_properties(gst_av_bench_fault_${case} PROPERTIES TIMEOUT 120)
    endforeach()

    if(WIN32)
        foreach(cpu_format BGRA NV12)
            add_test(NAME gst_av_bench_shared_cpu_${cpu_format}
                COMMAND fl_gst_av_bench $<TARGET_FILE:gstframelink>
                --shared-cpu --seconds 5 --size 64x64 --fps 30
                --format ${cpu_format} --latency-ms 0 --transport-only
                --no-output-preroll --pool 2 --video-queue 1
                --out ${CMAKE_CURRENT_BINARY_DIR} --label cpu-${cpu_format})
            set_tests_properties(gst_av_bench_shared_cpu_${cpu_format} PROPERTIES TIMEOUT 60)
        endforeach()
    endif()
    add_executable(fl_gst_local_av test/fl_gst_local_av.cpp)
    target_link_libraries(fl_gst_local_av PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(fl_gst_local_av PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstvideotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstaudiotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstaudio-1.0.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(fl_gst_local_av PRIVATE gstapp-1.0.lib)
    else()
        target_link_libraries(fl_gst_local_av PRIVATE PkgConfig::FL_GST_APP)
    endif()
    add_dependencies(fl_gst_local_av gstframelink)
    add_test(NAME gst_local_av COMMAND fl_gst_local_av $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_local_av PROPERTIES TIMEOUT 40)
    add_executable(framelink_gst_av samples/gst_av_example.cpp)
    target_link_libraries(framelink_gst_av PRIVATE framelink_gst_session)
    if(ANDROID)
        target_link_libraries(framelink_gst_av PRIVATE gstframelink
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstapp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstcoreelements.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgdp.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstgio.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstvideotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/gstreamer-1.0/libgstaudiotestsrc.a"
            "${FRAMELINK_GST_ANDROID_ROOT}/lib/libgstaudio-1.0.a"
            ${FL_ANDROID_SESSION_GIO_STATIC_LDFLAGS} ${FL_ANDROID_GST_STATIC_LDFLAGS})
    elseif(WIN32)
        target_link_libraries(framelink_gst_av PRIVATE gstapp-1.0.lib)
    else()
        target_link_libraries(framelink_gst_av PRIVATE PkgConfig::FL_GST_APP)
    endif()
    add_dependencies(framelink_gst_av gstframelink)
    if(NOT ANDROID AND Python3_Interpreter_FOUND)
        add_test(NAME m5b_gst_av_example COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test/m5b_gst_av_example.py
            --example $<TARGET_FILE:framelink_gst_av> --plugin $<TARGET_FILE:gstframelink>)
        set_tests_properties(m5b_gst_av_example PROPERTIES TIMEOUT 300)
        # M7.2: the example in the zero-added-delay primary profile (native
        # consumer memory, pool 2, unread queue 1, output queue 1, latency 0).
        add_test(NAME gst_av_example_primary COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test/m5b_gst_av_example.py
            --example $<TARGET_FILE:framelink_gst_av> --plugin $<TARGET_FILE:gstframelink> --profile-primary)
        set_tests_properties(gst_av_example_primary PROPERTIES TIMEOUT 180)
    endif()
    set_tests_properties(gst_av_timeline PROPERTIES TIMEOUT 20)
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session)
    add_executable(fl_gst_local_audio test/fl_gst_local_audio.cpp)
    target_link_libraries(fl_gst_local_audio PRIVATE framelink_gst_session)
    add_test(NAME gst_local_audio COMMAND fl_gst_local_audio)
    set_tests_properties(gst_local_audio PROPERTIES TIMEOUT 10)
endif()

if(FRAMELINK_BUILD_TESTS AND TARGET framelink_gst_session)
    add_executable(fl_gst_event_channel test/fl_gst_event_channel.cpp)
    target_link_libraries(fl_gst_event_channel PRIVATE framelink_gst_session)
    add_test(NAME gst_event_channel COMMAND fl_gst_event_channel)
    set_tests_properties(gst_event_channel PROPERTIES TIMEOUT 15)
endif()

# M5b task8 validation matrix suites (tools/m5b_validation_matrix.py runs them
# with repeats). Labels are appended so existing gpu/integration labels remain.
set(FL_M5B_AV_TESTS gst_session_transport gst_session_context gst_audio_sink gst_audio_source
    gst_event_channel gst_local_audio gst_av_timeline gst_av_validation gst_local_av gst_av_bin gst_av_src_bin gst_av_parity gst_av_qualification m5b_gst_av_example gst_av_example_primary)
# Video-only element regression: framelinksink/src behaviour that predates M5b
# and must remain unchanged with no session context.
set(FL_GST_VIDEO_REGRESSION_TESTS gst_native_producer_linux gst_native_source gst_native_producer_win
    gst_native_source_win gst_native_source_win_copy_negative gst_nv12_roundtrip gst_rgb10a2_roundtrip
    gst_timestamp_contract gst_pool_policy gst_sink_stats gst_preconnect_slots gst_policy_generation
    m5a_transport_relay m5a_transport_relay_audio_leads m5a_transport_relay_sync_negative)
foreach(_t IN LISTS FL_M5B_AV_TESTS)
    if(TEST ${_t})
        set_property(TEST ${_t} APPEND PROPERTY LABELS m5b_av)
    endif()
endforeach()
foreach(_t IN LISTS FL_GST_VIDEO_REGRESSION_TESTS)
    if(TEST ${_t})
        set_property(TEST ${_t} APPEND PROPERTY LABELS gst_video_regression)
    endif()
endforeach()

foreach(_bench win linux)
  if(FRAMELINK_BUILD_TESTS AND TARGET fl_gst_local_native_bench_${_bench} AND Python3_Interpreter_FOUND)
    add_test(NAME gst_local_native_bench_smoke_${_bench} COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/run_local_native_bench_smoke.py $<TARGET_FILE:fl_gst_local_native_bench_${_bench}> $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_local_native_bench_smoke_${_bench} PROPERTIES TIMEOUT 90 LABELS "gpu")
  endif()
endforeach()

if(FRAMELINK_BUILD_TESTS AND Python3_Interpreter_FOUND)
  add_test(NAME local_decoder_checker COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test/test_fl_gst_local_decoder_check.py)
  if(TARGET fl_gst_local_decoder_win)
    add_test(NAME gst_local_decoder_discovery_win COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test/fl_gst_local_decoder_check.py --exe $<TARGET_FILE:fl_gst_local_decoder_win> --plugin $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_local_decoder_discovery_win PROPERTIES TIMEOUT 90)
  endif()
endif()

if(FRAMELINK_BUILD_TESTS AND Python3_Interpreter_FOUND)
  add_test(NAME local_decoder_rate_checker COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/test_local_decoder_rate.py)
  if(TARGET fl_gst_local_decoder_rate_win)
    add_test(NAME gst_local_decoder_rate_smoke_win COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/run_local_decoder_rate_smoke.py $<TARGET_FILE:fl_gst_local_decoder_rate_win> $<TARGET_FILE:gstframelink>)
    set_tests_properties(gst_local_decoder_rate_smoke_win PROPERTIES TIMEOUT 90)
  endif()
endif()

# Off Windows, export only what the headers mark for export (FL_API,
# FL_GST_SESSION_API, the GStreamer plugin entry points), as the Windows DLLs
# do. Internal C++ classes, inline functions and template instantiations stay
# inside each library. tools/check_exports.py guards the resulting lists.
if(NOT WIN32)
    foreach(fl_visibility_target framelink framelink_gst_session gstframelink)
        if(TARGET ${fl_visibility_target})
            set_target_properties(${fl_visibility_target} PROPERTIES
                C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
        endif()
    endforeach()
endif()

# ---- Install and packages (M7.1, Jon 2026-12-01) -----------------------------
# cmake --install installs the libraries, the GStreamer plugin, every public
# header, a CMake package (find_package(framelink): framelink::framelink and,
# with GStreamer, framelink::gst_session) and pkg-config files. The
# install_consumer test builds a small program against the installed copy.
include(CMakePackageConfigHelpers)
set(FL_INSTALL_CMAKEDIR ${CMAKE_INSTALL_LIBDIR}/cmake/framelink)
install(TARGETS framelink
        EXPORT framelinkTargets
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        PUBLIC_HEADER DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
set(FL_HAS_GST_SESSION OFF)
if(TARGET framelink_gst_session)
    set(FL_HAS_GST_SESSION ON)
    install(TARGETS framelink_gst_session
            EXPORT framelinkTargets
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    install(FILES gst/framelink_session_transport.h gst/framelink_session_context.h
                  gst/framelink_memory_policy.h gst/framelink_native.h gst/framelink_meta.h
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/framelink)
endif()
if(TARGET gstframelink)
    if(ANDROID)
        # Android links the plugin statically into the app (gst_plugin_framelink_register).
        install(TARGETS gstframelink EXPORT framelinkTargets ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
    else()
        # Desktop: a loadable plugin in the conventional GStreamer directory
        # (point GST_PLUGIN_PATH at it).
        install(TARGETS gstframelink
                LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/gstreamer-1.0
                RUNTIME DESTINATION ${CMAKE_INSTALL_LIBDIR}/gstreamer-1.0)
    endif()
endif()
install(EXPORT framelinkTargets NAMESPACE framelink:: DESTINATION ${FL_INSTALL_CMAKEDIR})
configure_package_config_file(cmake/framelinkConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/framelinkConfig.cmake
    INSTALL_DESTINATION ${FL_INSTALL_CMAKEDIR})
write_basic_package_version_file(${CMAKE_CURRENT_BINARY_DIR}/framelinkConfigVersion.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/framelinkConfig.cmake
              ${CMAKE_CURRENT_BINARY_DIR}/framelinkConfigVersion.cmake
        DESTINATION ${FL_INSTALL_CMAKEDIR})
if(ANDROID)
    set(FL_PC_LIBS_PRIVATE "-landroid -llog")
elseif(UNIX)
    set(FL_PC_LIBS_PRIVATE "-lpthread")
else()
    set(FL_PC_LIBS_PRIVATE "")
endif()
configure_file(cmake/framelink.pc.in ${CMAKE_CURRENT_BINARY_DIR}/framelink.pc @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/framelink.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
if(FL_HAS_GST_SESSION)
    configure_file(cmake/framelink-gst-session.pc.in ${CMAKE_CURRENT_BINARY_DIR}/framelink-gst-session.pc @ONLY)
    install(FILES ${CMAKE_CURRENT_BINARY_DIR}/framelink-gst-session.pc DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
endif()

if(FRAMELINK_BUILD_TESTS AND NOT ANDROID)
    get_property(_fl_multi GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
    add_test(NAME install_consumer COMMAND ${CMAKE_COMMAND}
        -DFL_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}
        -DFL_WORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/install-consumer
        -DFL_CONSUMER_SRC=${CMAKE_CURRENT_SOURCE_DIR}/test/install_consumer
        -DFL_GENERATOR=${CMAKE_GENERATOR}
        -DFL_CONFIG=$<CONFIG>
        -DFL_HAS_GST_SESSION=${FL_HAS_GST_SESSION}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/test/install_consumer/run.cmake)
    set_tests_properties(install_consumer PROPERTIES TIMEOUT 300)
endif()

