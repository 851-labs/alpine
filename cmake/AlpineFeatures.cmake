include_guard(GLOBAL)

# Discover feature folders once per configure. The host chooses whether to run
# their tests. No Python, Blood or test targets are added for core-only users.
function(alpine_add_features name directory)
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "Invalid feature bundle name: ${name}")
    endif()
    find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
    get_filename_component(root "${directory}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    set(tool "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/features.py")
    if(NOT EXISTS "${tool}")
        set(tool "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/features.py")
    endif()
    get_filename_component(tools "${tool}" DIRECTORY)
    set(out "${CMAKE_CURRENT_BINARY_DIR}/alpine-features/${name}")
    file(MAKE_DIRECTORY "${out}")
    file(GLOB folders CONFIGURE_DEPENDS LIST_DIRECTORIES true "${root}/*")
    file(GLOB specs CONFIGURE_DEPENDS "${root}/*/feature.json" "${root}/*/package.blood")
    list(APPEND specs "${root}/contract.json" "${tool}" "${tools}/feature_plan.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${specs})

    execute_process(COMMAND "${Python3_EXECUTABLE}" "${tool}" generate
        "${out}/${name}.hpp" --root "${root}" --target "${name}"
        OUTPUT_VARIABLE packages OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_VARIABLE reason RESULT_VARIABLE status)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "${reason}")
    endif()

    add_library(${name} INTERFACE)
    target_include_directories(${name} INTERFACE "${out}")
    target_link_libraries(${name} INTERFACE Alpine::Core)
    foreach(package IN LISTS packages)
        set(prefix "${name}_${package}_rt")
        alpine_add_blood(${prefix} "${root}/${package}")
        get_target_property(dir ${prefix} INTERFACE_INCLUDE_DIRECTORIES)
        add_custom_command(OUTPUT "${out}/${package}.ok"
            COMMAND "${Python3_EXECUTABLE}" "${tool}" abi "${package}" "${dir}/${prefix}.h"
                --root "${root}" --target "${name}"
            COMMAND "${CMAKE_COMMAND}" -E touch "${out}/${package}.ok"
            DEPENDS ${prefix}_generate "${dir}/${prefix}.h" ${specs} VERBATIM)
        add_custom_target(${prefix}_abi DEPENDS "${out}/${package}.ok")
        add_dependencies(${name} ${prefix}_abi)
        target_link_libraries(${name} INTERFACE ${prefix})
    endforeach()
    set_target_properties(${name} PROPERTIES ALPINE_ROOT "${root}" ALPINE_PACKAGES "${packages}"
        ALPINE_TOOL "${tool}" ALPINE_PYTHON "${Python3_EXECUTABLE}")
endfunction()

function(alpine_test_features name trace_target ticks)
    get_target_property(root ${name} ALPINE_ROOT)
    get_target_property(packages ${name} ALPINE_PACKAGES)
    get_target_property(tool ${name} ALPINE_TOOL)
    get_target_property(python ${name} ALPINE_PYTHON)
    get_filename_component(tools "${tool}" DIRECTORY)
    foreach(package IN LISTS packages)
        add_test(NAME "${name}.rules.${package}" COMMAND "${CMAKE_COMMAND}" -E env
            "BLOOD=${ALPINE_BLOOD}" "${ALPINE_BASH}" "${tools}/blood.sh"
            "${root}/${package}" "${CMAKE_CURRENT_BINARY_DIR}" "${name}_${package}_rt" test)
    endforeach()
    add_test(NAME "${name}.replay" COMMAND "${python}" "${tool}" verify
        --root "${root}" --target "${name}" --ticks "${ticks}" "$<TARGET_FILE:${trace_target}>")
endfunction()
