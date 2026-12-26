cmake_minimum_required(VERSION 3.16)

project(GruppasLauncher VERSION 1.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS
    Core
    Quick
    Qml
    Gui
    Concurrent
    Network
    Multimedia
)

qt_standard_project_setup(REQUIRES 6.5)

# Находим все звуковые файлы .wav прямо в корне проекта
file(GLOB SOUND_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} "*.wav")

# Добавляем app.rc для иконки .exe приложения
qt_add_executable(appGruppasLauncher WIN32
    main.cpp
    launchercontroller.h
    launchercontroller.cpp
    app.rc
)

# Упаковываем QML и найденные звуки в ресурсы модуля
qt_add_qml_module(appGruppasLauncher
    URI GruppasLauncher
    VERSION 1.3
    QML_FILES
        Main.qml
        Skin3DView.qml
    RESOURCES
        app_icon.ico
        skin-agent/gruppas-skin-agent-1.0.jar
        ${SOUND_FILES}
)

target_link_libraries(appGruppasLauncher
    PRIVATE
        Qt6::Core
        Qt6::Quick
        Qt6::Qml
        Qt6::Gui
        Qt6::Concurrent
        Qt6::Network
        Qt6::Multimedia
)

if(WIN32)
    find_program(WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt
        HINTS "${Qt6_DIR}/../../../bin"
    )
    if(NOT WINDEPLOYQT_EXECUTABLE)
        message(FATAL_ERROR "windeployqt was not found in the selected Qt installation")
    endif()

    add_custom_command(TARGET appGruppasLauncher POST_BUILD
        COMMAND "${WINDEPLOYQT_EXECUTABLE}"
            --force
            --qmldir "${CMAKE_CURRENT_SOURCE_DIR}"
            --compiler-runtime
            "$<TARGET_FILE:appGruppasLauncher>"
        COMMENT "Deploying Qt runtime dependencies"
        VERBATIM
    )
endif()

include(GNUInstallDirs)
install(TARGETS appGruppasLauncher
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)