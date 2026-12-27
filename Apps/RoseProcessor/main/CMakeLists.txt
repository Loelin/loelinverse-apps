include("$ENV{TACTILITY_SDK_PATH}/TactilitySDK.cmake")

file(GLOB_RECURSE SOURCE_FILES Source/*.cpp)

# Gfx is vendored inside the app folder (../Libraries/Gfx relative to this file).
set(GFX_DIR ../Libraries/Gfx)
file(GLOB_RECURSE GFX_FILES ${GFX_DIR}/Source/*.cpp)

tactility_component_register(
    SRCS ${SOURCE_FILES} ${GFX_FILES}
    INCLUDE_DIRS ${GFX_DIR}/Include
    REQUIRES app-module graphics-module esp_driver_ppa binfont-module lvgl-module lvgl-window-manager-module
)
