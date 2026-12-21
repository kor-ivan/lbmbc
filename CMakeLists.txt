cmake_minimum_required(VERSION 3.16)

project(lbmbc
    VERSION 0.3.0
    LANGUAGES CXX)

set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# --- 3. Поиск зависимостей ---
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Core)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Core Network SerialBus SerialPort Concurrent)

# --- 3.1. Host-инструмент matiec (iec2c) ---
# Windows: полноценная сборка с WinFlexBison из FetchContent.
# Linux: прототип через системные bison/flex (см. cmake/matiec/CMakeLists.txt).
add_subdirectory(cmake/matiec "${CMAKE_BINARY_DIR}/matiec")


# --- 4. Создание БИБЛИОТЕКИ (lbmbc_lib) ---
# Теперь вся логика здесь
add_library(lbmbc_lib SHARED
  src/mbclient.h src/mbclient.cpp
  src/lbclient.h src/lbclient.cpp
  src/lbmodbusclient.h src/lbmodbusclient.cpp
  src/lbyaml.h src/lbyaml.cpp
  src/qtyaml.cpp
  src/icmp6scanner.h src/icmp6scanner.cpp
  src/discover.h src/discover.cpp
  src/lbconsole.h src/lbconsole.cpp
  src/lbprocess.h src/lbprocess.cpp
  src/lbtoolchain.h src/lbtoolchain.cpp
  resources/lbtoolchain.qrc
  src/lbbuild.h src/lbbuild.cpp resources/lbbuild.qrc
  src/lbstbuild.h src/lbstbuild.cpp resources/lbstbuild.qrc
  cmake/version.h.in
  src/lbmbc_global.h
  src/firmwarepackage.h src/firmwarepackage.cpp
  cmake/GenerateVersion.cmake
  src/lbupload.h src/lbupload.cpp
)
add_dependencies(lbmbc_lib iec2c)
target_compile_definitions(lbmbc_lib PRIVATE
    LBMBC_IEC2C_PATH=$<TARGET_FILE:iec2c>
)
add_subdirectory(external/yaml-cpp)
target_link_libraries(lbmbc_lib PUBLIC yaml-cpp::yaml-cpp)

# Настройки оптимизации XZ
set(XZ_NLS OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_XZ OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_XZDEC OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_LZMADEC OFF CACHE BOOL "" FORCE)
set(XZ_TOOL_LZMAINFO OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)

add_subdirectory(external/xz SYSTEM)
# Если таргеты созданы, мы принудительно переписываем их свойства COMPILE_OPTIONS.
# Это свойство Ninja и AUTOMOC читают в самую последнюю очередь перед запуском cc1plus.exe.
if(TARGET libgnu)
    set_property(TARGET libgnu PROPERTY COMPILE_OPTIONS "-w")
endif()
if(TARGET liblzma)
    set_property(TARGET liblzma PROPERTY COMPILE_OPTIONS "-w")
endif()
target_include_directories(lbmbc_lib SYSTEM PUBLIC external/xz/src/liblzma/api)
target_link_libraries(lbmbc_lib PRIVATE liblzma)


# Эта строка автоматически добавит #define LBMBC_LIBRARY при компиляции библиотеки
target_compile_definitions(lbmbc_lib PRIVATE LBMBC_LIBRARY)

set_target_properties(lbmbc_lib PROPERTIES
    OUTPUT_NAME "lbmbc"   # Имя файла будет lbmbc.dll
    PREFIX "lib"          # Явно добавляем lib в начало (будет liblbmbc.dll)
)

# Это сработает на Windows и будет проигнорировано на Linux
# set_target_properties(lbmbc_lib PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON)

# Пробрасываем пути к заголовкам (включая сгенерированный version.h)
target_include_directories(lbmbc_lib PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_BINARY_DIR}
)


# Линкуем зависимости к БИБЛИОТЕКЕ как PUBLIC.
# Это заставит lbcfg видеть Qt и yaml-cpp автоматически.
target_link_libraries(lbmbc_lib PUBLIC
    Qt${QT_VERSION_MAJOR}::Core
    Qt${QT_VERSION_MAJOR}::Network
    Qt${QT_VERSION_MAJOR}::SerialBus
    Qt${QT_VERSION_MAJOR}::SerialPort
    Qt${QT_VERSION_MAJOR}::Concurrent
    yaml-cpp::yaml-cpp
)

# === АВТО-ВЕРСИЯ: Создаем таргет для ежесборочной проверки Git и типа сборки ===
add_custom_target(lbmbc_version_check ALL
    COMMAND ${CMAKE_COMMAND}
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/GenerateVersion.cmake"
        "${CMAKE_CURRENT_SOURCE_DIR}"
        "${CMAKE_CURRENT_BINARY_DIR}"
        "${PROJECT_VERSION}"
        "${CMAKE_BUILD_TYPE}" # Передаем тип сборки шестым аргументом (ARGV6)
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/version.h"
    COMMENT "Checking Git repository status and build type for version.h..."
)

# --- 5. Создание ИСПОЛНЯЕМОГО ФАЙЛА (lbmbc) ---
# Собираем exe, если проект главный ИЛИ если родительский проект lbcfg разрешил сборку (не Debug)
if(PROJECT_IS_TOP_LEVEL OR BUILD_LBMBC_EXE)
    add_executable(lbmbc src/main.cpp)
    target_link_libraries(lbmbc PRIVATE lbmbc_lib)

    # Qt Creator задаёт QT_PLUGIN_PATH при запуске из IDE, но при запуске
    # lbmbc.exe напрямую из каталога сборки Qt ищет плагины только рядом
    # с исполняемым файлом. Копируем TLS-бэкенд, иначе не работает
    # `lbmbc toolchain install` (QNetworkAccessManager).
    if(WIN32 AND QT_VERSION_MAJOR EQUAL 6)
        set(_qt_tls_plugins "${QT6_INSTALL_PREFIX}/${QT6_INSTALL_PLUGINS}/tls")
        if(EXISTS "${_qt_tls_plugins}")
            add_custom_command(TARGET lbmbc POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${_qt_tls_plugins}"
                    "$<TARGET_FILE_DIR:lbmbc>/tls"
                COMMENT "Copying Qt TLS plugins next to lbmbc.exe"
                VERBATIM)
        endif()
    endif()

    # Страховка для Multi-config (Visual Studio/Xcode): отключаем сборку lbmbc при выборе Debug
    set_target_properties(lbmbc PROPERTIES
        EXCLUDE_FROM_DEFAULT_BUILD_DEBUG TRUE
    )

    message(STATUS "lbmbc executable target ADDED")
else()
    message(STATUS "lbmbc executable target SKIPPED (Debug mode)")
endif()


# === АВТО-ВЕРСИЯ: Подключаем сгенерированные заголовочные файлы к lbmbc ===
target_include_directories(lbmbc_lib PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_dependencies(lbmbc_lib lbmbc_version_check)

# --- 6. Инсталляция ---
include(GNUInstallDirs)

# Инсталлируем общую библиотеку lbmbc_lib всегда, независимо от конфигурации
install(TARGETS lbmbc_lib
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

# Инсталлируем исполняемый файл lbmbc, только если он был создан
if(TARGET lbmbc)
    install(TARGETS lbmbc
        RUNTIME DESTINATION .
        CONFIGURATIONS ${ALLOWED_LBMBC_CONFIG} # Динамически подставляем имя текущей не-Debug конфигурации
    )
endif()
