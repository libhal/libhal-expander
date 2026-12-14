# Copyright 2026 Khalil Estell and the libhal contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

cmake_minimum_required(VERSION 4.5)

project(libhal-expander LANGUAGES CXX)

# libhal cmake utilities from libhal-cmake-util
# Source: https://github.com/libhal/libhal-cmake-util
find_package(LibhalCMakeUtil REQUIRED)

find_package(libhal REQUIRED)
find_package(libhal-util REQUIRED)

libhal_project_init()
libhal_add_library(expander
    MODULES
        modules/hal.expander.cppm
        modules/canusb.cppm
        modules/pca9685.cppm
        modules/slcan.cppm
        modules/tca9548a.cppm
        modules/tla2528.cppm
    SOURCES
        src/canusb.cpp
        src/pca9685.cpp
        src/slcan.cpp
        src/tca9548a.cpp
        src/tla2528.cpp
)

target_link_libraries(expander
    PUBLIC
        libhal::libhal
        libhal::util
)

libhal_apply_compile_options(expander)
libhal_install_library(expander NAMESPACE libhal PACKAGE_NAME libhal-expander)
libhal_add_tests(expander
    TEST_NAMES
        canusb
        pca9685
        slcan
        tca9548a
        tla2528
    MODULES
        tests/test_expander.cppm
    LINK_LIBRARIES
        libhal::libhal
        libhal::util
    PACKAGES
        libhal
        libhal-util
)
