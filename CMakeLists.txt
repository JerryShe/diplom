cmake_minimum_required(VERSION 3.21)
project(ModbusMaster VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Sql SerialBus SerialPort Test)

find_program(WINDEPLOYQT_EXECUTABLE
    NAMES windeployqt windeployqt6
    HINTS "${Qt6_DIR}/../../../bin" "$ENV{QTDIR}/bin" "$ENV{CMAKE_PREFIX_PATH}/bin"
)

enable_testing()

add_executable(ModbusMaster WIN32
    src/main.cpp
    src/MainWindow.h
    src/MainWindow.cpp
    src/ModbusParsedCommand.h
    src/ModbusParsedCommand.cpp
    src/ModbusFunctions.h
    src/ModbusMasterService.h
    src/ModbusMasterService.cpp
    src/ModbusMasterClients.h
    src/ModbusMasterClients.cpp
    src/LogDecoder.h
    src/LogDecoder.cpp
    src/LogEntry.h
    src/LogTextProxyModel.h
    src/LogTextProxyModel.cpp
    src/DbInterface.h
    src/DbInterface.cpp
    src/EditMessageDialog.h
    src/EditMessageDialog.cpp
)

target_link_libraries(ModbusMaster PRIVATE
    Qt6::Widgets
    Qt6::Sql
    Qt6::SerialBus
    Qt6::SerialPort
)

target_include_directories(ModbusMaster PRIVATE src)
install(TARGETS ModbusMaster RUNTIME DESTINATION bin)

add_executable(ModbusEmulator WIN32
    src/emulator_main.cpp
    src/EmulatorWindow.h
    src/EmulatorWindow.cpp
    src/EmuState.h
    src/EmuState.cpp
    src/EmuPduHandler.h
    src/EmuPduHandler.cpp
    src/EmuModbusTcpServer.h
    src/EmuModbusRtuSerialServer.h
)
target_link_libraries(ModbusEmulator PRIVATE
    Qt6::Widgets
    Qt6::SerialBus
    Qt6::SerialPort
)
target_include_directories(ModbusEmulator PRIVATE src)

if(WIN32 AND WINDEPLOYQT_EXECUTABLE)
    add_custom_command(TARGET ModbusMaster POST_BUILD
        COMMAND "${WINDEPLOYQT_EXECUTABLE}" --compiler-runtime --no-translations "$<TARGET_FILE:ModbusMaster>"
        VERBATIM)
    add_custom_command(TARGET ModbusEmulator POST_BUILD
        COMMAND "${WINDEPLOYQT_EXECUTABLE}" --compiler-runtime --no-translations "$<TARGET_FILE:ModbusEmulator>"
        VERBATIM)
endif()

add_executable(ModbusTcpSmoke
    src/modbus_tcp_smoke.cpp
)
target_link_libraries(ModbusTcpSmoke PRIVATE
    Qt6::Core
    Qt6::SerialBus
)

add_executable(ModbusIntegrationTest
    tests/modbus_integration_test.cpp
    src/EmuState.cpp
    src/EmuPduHandler.cpp
    src/ModbusParsedCommand.cpp
    src/ModbusMasterClients.cpp
    src/LogDecoder.cpp
)
target_link_libraries(ModbusIntegrationTest PRIVATE
    Qt6::Core
    Qt6::SerialBus
    Qt6::Network
    Qt6::Test
)
target_include_directories(ModbusIntegrationTest PRIVATE src)

set_target_properties(ModbusIntegrationTest PROPERTIES AUTOMOC_COMPILER_PREDEFINES OFF)

file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/ModbusIntegrationTest_autogen/include")

add_test(NAME ModbusIntegration COMMAND ModbusIntegrationTest)
include(CPack)
