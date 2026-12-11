cmake_minimum_required(VERSION 3.10)
project(SolarEnergySystem CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_executable(solar main.cpp Utils.cpp Models.cpp SolarSystem.cpp SolarSystemReports.cpp
               SolarSystemIO.cpp Menu.cpp TestRunner.cpp)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9.1)
  target_link_libraries(solar stdc++fs)   # std::filesystem on old GCC / MinGW 8
endif()
