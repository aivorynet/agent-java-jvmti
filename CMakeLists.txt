cmake_minimum_required(VERSION 3.10)
project(aivory_jvmti VERSION 0.1.1 LANGUAGES C)
set(PROJECT_HOMEPAGE_URL "https://aivory.net/monitor/")

set(CMAKE_C_STANDARD 11)

# Find Java
find_package(Java REQUIRED)
find_package(JNI REQUIRED)

if(NOT JNI_FOUND)
    message(FATAL_ERROR "JNI not found. Set JAVA_HOME environment variable.")
endif()

message(STATUS "JNI include dirs: ${JNI_INCLUDE_DIRS}")

# Add the JVMTI agent library
add_library(aivory_jvmti SHARED
    src/aivory_jvmti.c
)

target_include_directories(aivory_jvmti PRIVATE
    ${JNI_INCLUDE_DIRS}
    include
)

# Platform-specific settings
if(WIN32)
    set_target_properties(aivory_jvmti PROPERTIES
        OUTPUT_NAME "aivory_jvmti"
        SUFFIX ".dll"
    )
elseif(APPLE)
    set_target_properties(aivory_jvmti PROPERTIES
        OUTPUT_NAME "aivory_jvmti"
        SUFFIX ".dylib"
    )
else()
    set_target_properties(aivory_jvmti PROPERTIES
        OUTPUT_NAME "aivory_jvmti"
        PREFIX "lib"
        SUFFIX ".so"
    )
    target_compile_options(aivory_jvmti PRIVATE -fPIC)
endif()

# Install
install(TARGETS aivory_jvmti
    LIBRARY DESTINATION lib
    RUNTIME DESTINATION bin
)
