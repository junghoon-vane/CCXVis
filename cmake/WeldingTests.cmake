option(CCXVIS_TEST_WELDING "Run the CalculiX 2.23 welding output regression tests" OFF)
set(CCXVIS_CCX_EXECUTABLE "" CACHE FILEPATH "Absolute path to the CalculiX 2.23 executable")

if(NOT BUILD_TESTING OR NOT CCXVIS_TEST_WELDING)
    return()
endif()

if(NOT IS_ABSOLUTE "${CCXVIS_CCX_EXECUTABLE}" OR NOT EXISTS "${CCXVIS_CCX_EXECUTABLE}"
   OR IS_DIRECTORY "${CCXVIS_CCX_EXECUTABLE}")
    message(FATAL_ERROR "Set CCXVIS_CCX_EXECUTABLE to the absolute path of a CalculiX 2.23 executable")
endif()

add_executable(welding_frd_test tests/welding_frd_test.cpp)
target_link_libraries(welding_frd_test PRIVATE ccxvis_frd)

if(CCXVIS_BUILD_GUI)
    add_executable(welding_dat_test tests/welding_dat_test.cpp)
    target_link_libraries(welding_dat_test PRIVATE ccxvis_ui)
endif()

set(welding_output_dir "${CMAKE_CURRENT_BINARY_DIR}/welding")
foreach(case_name IN ITEMS free gradient conduction)
    set(case_dir "${welding_output_dir}/${case_name}")
    set(job "${case_dir}/${case_name}")
    set(test_prefix "welding_${case_name}")
    set(solver_fixture "${test_prefix}_outputs")
    set(frd_fixture "${test_prefix}_frd_checked")

    add_test(NAME ${test_prefix}_solve
        COMMAND "${CMAKE_COMMAND}"
            "-DCCX_EXECUTABLE=${CCXVIS_CCX_EXECUTABLE}"
            "-DDECK=${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/welding/${case_name}.inp"
            "-DCASE_DIR=${case_dir}"
            -P "${CMAKE_CURRENT_LIST_DIR}/RunWeldingCase.cmake")
    set_tests_properties(${test_prefix}_solve PROPERTIES
        FIXTURES_SETUP "${solver_fixture}" LABELS welding TIMEOUT 60)

    add_test(NAME ${test_prefix}_frd COMMAND welding_frd_test "${case_name}" "${job}.frd")
    set_tests_properties(${test_prefix}_frd PROPERTIES
        FIXTURES_REQUIRED "${solver_fixture}" FIXTURES_SETUP "${frd_fixture}" LABELS welding)

    if(CCXVIS_BUILD_GUI)
        add_test(NAME ${test_prefix}_dat
            COMMAND welding_dat_test "${case_name}" "${job}.dat" "${job}.frd")
        set_tests_properties(${test_prefix}_dat PROPERTIES FIXTURES_REQUIRED "${solver_fixture};${frd_fixture}"
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS welding)
    endif()
endforeach()

set(welding_free_job "${welding_output_dir}/free/free")
add_test(NAME welding_frd_negative
    COMMAND welding_frd_test --negative "${welding_free_job}.frd" "${CMAKE_CURRENT_BINARY_DIR}/welding-negative/frd")
set_tests_properties(welding_frd_negative PROPERTIES
    FIXTURES_REQUIRED "welding_free_outputs;welding_free_frd_checked" LABELS welding_negative)

if(CCXVIS_BUILD_GUI)
    add_test(NAME welding_dat_negative
        COMMAND welding_dat_test --negative "${welding_free_job}.dat" "${welding_free_job}.frd")
    set_tests_properties(welding_dat_negative PROPERTIES
        FIXTURES_REQUIRED "welding_free_outputs;welding_free_frd_checked"
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" LABELS welding_negative)
endif()
