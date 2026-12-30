cmake_minimum_required(VERSION 3.20)
project(Alpine LANGUAGES CXX)

add_library(alpine_core INTERFACE)
add_library(Alpine::Core ALIAS alpine_core)
set_target_properties(alpine_core PROPERTIES EXPORT_NAME Core)
target_compile_features(alpine_core INTERFACE cxx_std_17)
target_include_directories(alpine_core INTERFACE
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    "$<INSTALL_INTERFACE:include>")
include(cmake/AlpineBlood.cmake)
include(cmake/AlpineFeatures.cmake)

# Embedding must not add test targets or install rules to the parent.
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    enable_testing()
    add_executable(alpine_world tests/world.cpp)
    target_link_libraries(alpine_world PRIVATE Alpine::Core)
    add_test(NAME world COMMAND alpine_world)
    add_executable(alpine_collision tests/collision.cpp)
    target_link_libraries(alpine_collision PRIVATE Alpine::Core)
    add_test(NAME collision COMMAND alpine_collision)
    add_executable(alpine_capsule tests/capsule.cpp)
    target_link_libraries(alpine_capsule PRIVATE Alpine::Core)
    add_test(NAME capsule COMMAND alpine_capsule)
    add_executable(alpine_character tests/character.cpp)
    target_link_libraries(alpine_character PRIVATE Alpine::Core)
    add_test(NAME character COMMAND alpine_character)
    add_executable(alpine_raster tests/raster.cpp)
    target_link_libraries(alpine_raster PRIVATE Alpine::Core)
    add_test(NAME raster COMMAND alpine_raster)

    install(TARGETS alpine_core EXPORT AlpineTargets)
    install(EXPORT AlpineTargets NAMESPACE Alpine:: DESTINATION lib/cmake/Alpine)
    install(FILES cmake/AlpineConfig.cmake cmake/AlpineBlood.cmake tools/blood.sh
            cmake/AlpineFeatures.cmake tools/features.py tools/feature_plan.py tools/feature_new.py
            DESTINATION lib/cmake/Alpine)
    install(DIRECTORY include/alpine DESTINATION include)
endif()
