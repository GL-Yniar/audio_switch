cmake_minimum_required(VERSION 4.0)
project(AudioSwitch LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(AudioSwitch
    main.cpp
    src/logger.cpp
    src/audio_device.cpp
    src/autostart.cpp
)

# 链接 Windows 多媒体库
target_link_libraries(AudioSwitch PRIVATE
    ole32
    mmdevapi
)

# Windows: UTF-8 source, no console window
target_compile_options(AudioSwitch PRIVATE /utf-8)
set_target_properties(AudioSwitch PROPERTIES
    WIN32_EXECUTABLE TRUE
    LINK_FLAGS "/ENTRY:wWinMainCRTStartup"
)
