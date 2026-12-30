include_guard(GLOBAL)

# A package produces a single release archive shared by all configurations.
# Each package name is also its C runtime prefix and generated header stem.
function(alpine_add_blood name package)
    if(NOT name MATCHES "^[a-z][a-z0-9_]*$")
        message(FATAL_ERROR "Blood target must be a lowercase C identifier: ${name}")
    endif()
    if(CMAKE_CROSSCOMPILING AND NOT ALPINE_BLOOD_TARGET)
        message(FATAL_ERROR "Set ALPINE_BLOOD_TARGET to the Blood target for this toolchain")
    endif()
    find_program(ALPINE_BASH bash REQUIRED)
    find_program(ALPINE_BLOOD blood REQUIRED)
    get_filename_component(src "${package}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    if(NOT EXISTS "${src}/package.blood")
        message(FATAL_ERROR "Missing ${src}/package.blood")
    endif()
    set(driver "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/blood.sh")
    if(NOT EXISTS "${driver}")
        set(driver "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../tools/blood.sh")
    endif()
    set(out "${CMAKE_CURRENT_BINARY_DIR}/alpine-blood/${name}")
    file(MAKE_DIRECTORY "${out}")
    file(GLOB_RECURSE sources CONFIGURE_DEPENDS "${src}/*.blood")
    # Track removals as well as edits without touching the package checkout.
    file(CONFIGURE OUTPUT "${out}/sources.txt" CONTENT "@sources@" @ONLY)
    add_custom_command(
        OUTPUT "${out}/${name}.h" "${out}/${name}.a"
        COMMAND "${CMAKE_COMMAND}" -E env "BLOOD=${ALPINE_BLOOD}"
            "ALPINE_BLOOD_TARGET=${ALPINE_BLOOD_TARGET}"
            "${ALPINE_BASH}" "${driver}" "${src}" "${out}" "${name}"
        DEPENDS ${sources} "${out}/sources.txt" "${driver}" "${ALPINE_BLOOD}"
        VERBATIM)
    add_custom_target(${name}_generate DEPENDS "${out}/${name}.h" "${out}/${name}.a")
    add_library(${name} STATIC IMPORTED GLOBAL)
    set_target_properties(${name} PROPERTIES
        IMPORTED_LOCATION "${out}/${name}.a"
        INTERFACE_INCLUDE_DIRECTORIES "${out}")
    add_dependencies(${name} ${name}_generate)
endfunction()
