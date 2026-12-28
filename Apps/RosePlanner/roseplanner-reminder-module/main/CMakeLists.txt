include("$ENV{TACTILITY_SDK_PATH}/TactilitySDK.cmake")

file(GLOB_RECURSE SOURCE_FILES Source/*.c*)

# Reuse the app's pure date, database and reminder logic instead of duplicating
# the planner.db format or the trigger rules in the background service.
set(ROSE_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../roseplanner/main/Source")
set(ROSE_SHARED_SOURCES
    ${ROSE_SOURCE_DIR}/Date.cpp
    ${ROSE_SOURCE_DIR}/BoardMath.cpp
    ${ROSE_SOURCE_DIR}/ColorMath.cpp
    ${ROSE_SOURCE_DIR}/DemoData.cpp
    ${ROSE_SOURCE_DIR}/Reminder.cpp
    ${ROSE_SOURCE_DIR}/PlannerData.cpp
)

tactility_component_register(
    SRCS ${SOURCE_FILES} ${ROSE_SHARED_SOURCES}
    INCLUDE_DIRS ${ROSE_SOURCE_DIR}
    REQUIRES app-module notification-module
)
