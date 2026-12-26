cmake_minimum_required(VERSION 3.26)
project(disambiguate_cpp LANGUAGES CXX)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(SANITIZE "Stop at every wrong memory access and at undefined behaviour" OFF)

find_package(Python 3.12 REQUIRED COMPONENTS Interpreter Development.Module Development.SABIModule)
find_package(nanobind CONFIG REQUIRED)

nanobind_add_module(disambiguate_cpp STABLE_ABI NB_STATIC NOMINSIZE LTO
  src/address.cpp src/capitals.cpp src/json.cpp src/model.cpp src/module.cpp
  src/names.cpp src/person.cpp src/reader.cpp src/text.cpp)

# The answers must be the same on every machine, to the last bit: no fused or reordered sums.
if(MSVC)
  target_compile_options(disambiguate_cpp PRIVATE /fp:precise /utf-8 /W4)
else()
  target_compile_options(disambiguate_cpp PRIVATE -ffp-contract=off -fno-fast-math -Wall -Wextra)
endif()
if(SANITIZE)
  target_compile_options(disambiguate_cpp PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
  target_link_options(disambiguate_cpp PRIVATE -fsanitize=address,undefined)
endif()

install(TARGETS disambiguate_cpp LIBRARY DESTINATION disambiguate_me)
