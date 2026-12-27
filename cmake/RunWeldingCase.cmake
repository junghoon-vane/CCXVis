cmake_minimum_required(VERSION 3.20)

foreach(argument IN ITEMS CCX_EXECUTABLE DECK CASE_DIR)
    if(NOT DEFINED ${argument} OR "${${argument}}" STREQUAL "")
        message(FATAL_ERROR "Missing -D${argument} for the welding solver test")
    endif()
endforeach()

get_filename_component(case_name "${DECK}" NAME_WE)
set(job "${CASE_DIR}/${case_name}")
file(MAKE_DIRECTORY "${CASE_DIR}")
file(REMOVE "${job}.frd" "${job}.dat" "${job}.sta" "${job}.stdout" "${job}.stderr")
configure_file("${DECK}" "${job}.inp" COPYONLY)

set(ENV{OMP_NUM_THREADS} 1)
set(ENV{MKL_NUM_THREADS} 1)
set(ENV{CCX_NPROC_EQUATION_SOLVER} 1)
set(ENV{CCX_NPROC_STIFFNESS} 1)
set(ENV{CCX_NPROC_RESULTS} 1)

# The stock CCX 2.23 -v command prints its version and exits with status 201.
execute_process(
    COMMAND "${CCX_EXECUTABLE}" -v
    WORKING_DIRECTORY "${CASE_DIR}"
    RESULT_VARIABLE version_status
    OUTPUT_VARIABLE version_stdout
    ERROR_VARIABLE version_stderr
    TIMEOUT 5)
if(NOT (version_status STREQUAL "0" OR version_status STREQUAL "201")
    OR NOT "${version_stdout}\n${version_stderr}" MATCHES "(^|\n)[ \t]*This is Version 2[.]23[ \t\r]*(\n|$)")
    message(FATAL_ERROR
        "Expected CalculiX version 2.23 from ${CCX_EXECUTABLE} -v (exit status ${version_status})\n"
        "${version_stdout}${version_stderr}")
endif()

execute_process(
    COMMAND "${CCX_EXECUTABLE}" -i "${case_name}"
    WORKING_DIRECTORY "${CASE_DIR}"
    RESULT_VARIABLE solve_status
    OUTPUT_FILE "${job}.stdout"
    ERROR_FILE "${job}.stderr"
    TIMEOUT 45)
set(log_paths "See ${job}.stdout and ${job}.stderr")
if(NOT solve_status STREQUAL "0")
    message(FATAL_ERROR "CalculiX case ${case_name} failed with exit status ${solve_status}. ${log_paths}")
endif()

file(READ "${job}.stdout" solve_stdout)
file(READ "${job}.stderr" solve_stderr)
if(NOT solve_stdout MATCHES "(^|\n)[ \t]*CalculiX Version 2[.]23,")
    message(FATAL_ERROR "Expected CalculiX version 2.23 in the solve banner. ${log_paths}")
endif()
if(solve_stdout MATCHES "[*]ERROR" OR solve_stderr MATCHES "[*]ERROR")
    message(FATAL_ERROR "CalculiX reported *ERROR for ${case_name}. ${log_paths}")
endif()
if(NOT solve_stdout MATCHES "(^|\n)[ \t]*Job finished[ \t\r]*(\n|$)")
    message(FATAL_ERROR "CalculiX did not report 'Job finished' for ${case_name}. ${log_paths}")
endif()

foreach(extension IN ITEMS frd dat sta)
    set(path "${job}.${extension}")
    if(NOT EXISTS "${path}" OR IS_DIRECTORY "${path}")
        message(FATAL_ERROR "CalculiX output missing at ${path}. ${log_paths}")
    endif()
    file(SIZE "${path}" size)
    if(size EQUAL 0)
        message(FATAL_ERROR "CalculiX output empty at ${path}. ${log_paths}")
    endif()
endforeach()

file(STRINGS "${job}.sta" sta_rows REGEX "^[ \t]*[0-9]")
if(sta_rows STREQUAL "")
    message(FATAL_ERROR "No converged .sta row in ${job}.sta. ${log_paths}")
endif()
list(GET sta_rows -1 last_row)
# CCX adds U to the attempt field for an unconverged increment.
set(sta_real "[+-]?[0-9]+[.][0-9]+[Ee][+-][0-9]+")
if(NOT last_row MATCHES
    "^[ \t]*([0-9]+)[ \t]+[1-9][0-9]*[ \t]+[1-9][0-9]*[ \t]+[0-9]+[ \t]+(${sta_real})[ \t]+${sta_real}[ \t]+${sta_real}[ \t]*$")
    message(FATAL_ERROR "Expected a final converged .sta row in ${job}.sta, found '${last_row}'. ${log_paths}")
endif()
if(NOT CMAKE_MATCH_1 EQUAL 4 OR NOT CMAKE_MATCH_2 EQUAL 4)
    message(FATAL_ERROR "Expected final step 4 at 4 s in ${job}.sta, found '${last_row}'. ${log_paths}")
endif()

message(STATUS "CalculiX 2.23 completed ${case_name} at step 4, total time 4 s. ${log_paths}")
