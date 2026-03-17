cmake_minimum_required(VERSION 3.20)
project(WzProxy VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Qt6
find_package(Qt6 REQUIRED COMPONENTS Core Widgets Network Gui)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Boost
find_package(Boost REQUIRED COMPONENTS system)

# OpenSSL
find_package(OpenSSL REQUIRED)

# Include directories
include_directories(${CMAKE_SOURCE_DIR}/include)
include_directories(${CMAKE_SOURCE_DIR}/libs)

# Headers with Q_OBJECT (for MOC)
set(MOC_HEADERS
    include/tray_app.h
    include/settings_dialog.h
    include/first_run_dialog.h
)

# Sources
set(CORE_SOURCES
    src/socks5_server.cpp
    src/websocket_client.cpp
    src/mtproto.cpp
    src/proxy_logic.cpp
    src/connection_manager.cpp
    src/config.cpp
    src/logger.cpp
    src/utils.cpp
)

set(GUI_SOURCES
    src/main.cpp
    src/tray_app.cpp
    src/settings_dialog.cpp
    src/first_run_dialog.cpp
)

# Executable
add_executable(${PROJECT_NAME} ${CORE_SOURCES} ${GUI_SOURCES} ${MOC_HEADERS})

target_link_libraries(${PROJECT_NAME}
    Qt6::Core
    Qt6::Widgets
    Qt6::Network
    Qt6::Gui
    Boost::system
    OpenSSL::SSL
    OpenSSL::Crypto
)

# Windows specific
if(WIN32)
    target_link_libraries(${PROJECT_NAME} ws2_32)
    set_target_properties(${PROJECT_NAME} PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

# Install
install(TARGETS ${PROJECT_NAME} DESTINATION bin)
