SET(SURVIVE_TESTS
        reproject
        check_generated barycentric_svd optimizer
        rotate_angvel export_config)

set(barycentric_svd_ADDITIONAL_SRCS ../barycentric_svd/barycentric_svd.c)

IF(NOT WIN32)
    LIST(APPEND SURVIVE_TESTS watchman)
    set(watchman_ADDITIONAL_LIBS driver_vive)
endif()
SET(SURVIVE_TESTS_EXE)
if(UNIX AND NOT USE_HIDAPI AND TARGET driver_vive)
    add_executable(test-vive-usb vive_usb.c)
    target_link_libraries(test-vive-usb survive ${LIBUSB_LIBRARY})
    foreach(case quiet late empty queued alloc submit retry wired rf transient disconnect
                 config config-fail config-alloc config-active)
        add_test(NAME vive-usb-${case} COMMAND test-vive-usb ${case})
        set_tests_properties(vive-usb-${case} PROPERTIES TIMEOUT 5)
    endforeach()
    list(APPEND SURVIVE_TESTS_EXE test-vive-usb)
endif()
foreach(test ${SURVIVE_TESTS})
    list(APPEND SURVIVE_TESTS_EXE test-${test})
    add_executable(test-${test} ${test}.c main.c ${${test}_ADDITIONAL_SRCS})
    target_link_libraries(test-${test} survive ${${test}_ADDITIONAL_LIBS})
    add_test(NAME ${test} COMMAND test-${test})
    add_dependencies(test-${test} survive_plugins)
    set_target_properties(test-${test} PROPERTIES FOLDER "tests")
endforeach()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT BUILD_STATIC)
    # Observe the real worker's lock attempt via ELF symbol interposition.
    add_executable(native_shutdown_test native_shutdown.c)
    target_include_directories(native_shutdown_test PRIVATE ..)
    target_link_libraries(native_shutdown_test survive Threads::Threads ${CMAKE_DL_LIBS})
    set_property(TARGET native_shutdown_test APPEND_STRING PROPERTY LINK_FLAGS " -Wl,--export-dynamic")
    add_dependencies(native_shutdown_test survive_plugins)
    list(APPEND SURVIVE_TESTS_EXE native_shutdown_test)
    foreach(mode idle queued polling)
        add_test(NAME native_shutdown_${mode} COMMAND native_shutdown_test ${mode}
                 "${CMAKE_CURRENT_BINARY_DIR}/native-shutdown-${mode}")
        set_tests_properties(native_shutdown_${mode} PROPERTIES TIMEOUT 5)
    endforeach()
endif()

add_definitions(-DDEBUG_WATCHMAN)

add_executable(test_replays test_replays.c)
set_target_properties(test_replays PROPERTIES FOLDER "tests")
add_dependencies(test_replays ${SURVIVE_BUILT_PLUGINS})
target_link_libraries(test_replays survive)

if(NOT EXISTS ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data)
    execute_process(COMMAND git clone https://github.com/jdavidberger/libsurvive-extras-data.git ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data)
endif()

# These tests were broken by a recent change and work needs to be done to fix them. Specifically this is targeted
# for a change that let LH be repositioned when it seemed the measurements were off but too many users reported this
# led perfectly fine LH positions being discarded.
SET(TEST_EXCLUSION_LIST
        ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data/tests/tracker-lh-move.pcap.gz
        ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data/tests/flip_out_lh_solve.rec.gz
        ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data/tests/gss_trial1_trim.rec.gz
        ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data/tests/openvr-shake-comparison-test.rec.gz

# Ignore this test for now; we don't have good ootx for it
    ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data/tests/index-yank-up-down.rec.gz
  )

IF(NOT WIN32)
    file(GLOB REC_FILES ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data/tests/*.rec.gz)
    list(REMOVE_ITEM REC_FILES ${TEST_EXCLUSION_LIST})

    foreach(REC_FILE ${REC_FILES})
        get_filename_component(REC_FILE_NAME ${REC_FILE} NAME)
        add_test(NAME ${REC_FILE_NAME} COMMAND $<TARGET_FILE:test_replays> ${REC_FILE})
    endforeach()
ENDIF()

if(PCAP_LIBRARY)
    file(GLOB REC_FILES ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data/tests/*.pcap.gz)
    list(REMOVE_ITEM REC_FILES ${TEST_EXCLUSION_LIST})

    foreach(REC_FILE ${REC_FILES})
        get_filename_component(REC_FILE_NAME ${REC_FILE} NAME)
        add_test(NAME ${REC_FILE_NAME}_pcap COMMAND $<TARGET_FILE:test_replays> ${REC_FILE})
    endforeach()

    # This calibrates a wireless tracker with 4 lh. Originally OOTX didn't work.
    add_test(NAME tracker-cal-attempt-pcap-no-ootx COMMAND $<TARGET_FILE:test_replays> ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data/tests/tracker-cal-attempt.pcap.gz --force-ootx)
endif()

include(ExternalProject)

ExternalProject_Add(libsurvive-extras-data
        GIT_REPOSITORY https://github.com/jdavidberger/libsurvive-extras-data.git
        BUILD_COMMAND ""
        INSTALL_COMMAND ""
        CONFIGURE_COMMAND ""
        UPDATE_DISCONNECTED ON
        SOURCE_DIR ${CMAKE_CURRENT_BINARY_DIR}/libsurvive-extras-data
        )

add_custom_target(run_all_tests COMMAND ${CMAKE_CTEST_COMMAND} -j 30 --output-on-failure DEPENDS test_replays libsurvive-extras-data survive_plugins ${SURVIVE_TESTS_EXE})
