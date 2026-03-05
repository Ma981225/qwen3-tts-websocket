cmake_minimum_required(VERSION 3.14)
project(qwen_tts_realtime CXX)

set(CMAKE_CXX_STANDARD 17)

# nlohmann/json（头文件库）
include(FetchContent)
FetchContent_Declare(json
  GIT_REPOSITORY https://github.com/nlohmann/json.git
  GIT_TAG        v3.11.2
)
FetchContent_MakeAvailable(json)

find_package(Boost 1.70 REQUIRED COMPONENTS system)
find_package(OpenSSL REQUIRED)

add_executable(qwen_tts_realtime_demo
    src/main.cpp
    src/qwen_tts_realtime_client.cpp
)

target_include_directories(qwen_tts_realtime_demo PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${Boost_INCLUDE_DIRS}
)

target_link_libraries(qwen_tts_realtime_demo PRIVATE
    nlohmann_json::nlohmann_json
    Boost::system
    OpenSSL::SSL
)

# Windows 下需要链接 ws2_32
if(WIN32)
    target_link_libraries(qwen_tts_realtime_demo PRIVATE ws2_32)
endif()
