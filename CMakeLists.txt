cmake_minimum_required(VERSION 3.16)
project(smartnvme LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt5 REQUIRED COMPONENTS Widgets)

add_executable(smartnvme
    src/main.cpp
    src/mainwindow.cpp
    src/drivecard.cpp
    src/nvme.cpp
)

target_include_directories(smartnvme PRIVATE src)
target_link_libraries(smartnvme PRIVATE Qt5::Widgets)

install(TARGETS smartnvme RUNTIME DESTINATION bin)