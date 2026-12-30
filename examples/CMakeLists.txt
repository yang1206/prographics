cmake_minimum_required(VERSION 3.16)

project(ProGraphicsExamples LANGUAGES CXX)

# 设置CMake变量
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# 设置输出目录
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

# 查找Qt依赖
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets OpenGLWidgets OpenGL)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets OpenGLWidgets OpenGL)


add_executable(ProGraphicsPanels panel_demo.cpp)
target_link_libraries(ProGraphicsPanels PRIVATE ProGraphics::ProGraphics Qt6::Widgets Qt6::OpenGLWidgets)
target_compile_definitions(ProGraphicsPanels PRIVATE PROGRAPHICS_IMPORTS)

# 单独添加主要文件
list(APPEND EXAMPLE_SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/theme_selector.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/chart_export_dialog.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/chart_print_page.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/chart_export_dialog.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/mainwindow.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/mainwindow.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/main.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/offline_demo.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/offline_demo.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/line_chart_demo.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/line_chart_demo.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/line_link_demo.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/line_axis_demo.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/line_chart_acceptance.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/stress_test_dialog.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/stress_test_dialog.cpp"
)

# 创建可执行文件
qt_add_executable(ProGraphicsExamples
        ${EXAMPLE_SOURCES}
        MANUAL_FINALIZATION
)

# 简化MOC设置，避免复杂选项
set_target_properties(ProGraphicsExamples PROPERTIES
        AUTOMOC ON
        AUTORCC ON
        AUTOUIC ON
)
target_compile_definitions(ProGraphicsExamples
        PRIVATE
        PROGRAPHICS_IMPORTS
        QT_SHARED
        PROGRAPHICS_EXAMPLE_BUILD_TYPE="$<CONFIG>"
)

if (WIN32)
    target_link_libraries(ProGraphicsExamples PRIVATE psapi)
endif ()

# 包含二进制目录以找到生成的导出头文件
target_include_directories(ProGraphicsExamples
        PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_BINARY_DIR}/include
)
 
# 链接ProGraphics库
target_link_libraries(ProGraphicsExamples
        PRIVATE
        ProGraphics::ProGraphics
        Qt${QT_VERSION_MAJOR}::Widgets
        Qt${QT_VERSION_MAJOR}::OpenGL
        Qt${QT_VERSION_MAJOR}::OpenGLWidgets
)

# 设置编译选项
if (MSVC)
    target_compile_options(ProGraphicsExamples
            PRIVATE
            /W4
            /utf-8
    )
endif ()

find_package(Qt6PrintSupport ${Qt6Core_VERSION} EXACT QUIET HINTS "${Qt6_DIR}/../Qt6PrintSupport")
if (TARGET Qt6::PrintSupport)
    target_link_libraries(ProGraphicsExamples PRIVATE Qt6::PrintSupport)
    target_compile_definitions(ProGraphicsExamples PRIVATE PROGRAPHICS_EXAMPLE_PRINT)
endif ()

# 完成Qt设置
qt_finalize_executable(ProGraphicsExamples)
