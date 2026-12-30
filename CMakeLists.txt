cmake_minimum_required(VERSION 3.16)

project(ProGraphics
        VERSION 1.0.0
        DESCRIPTION "A Qt-based OpenGL graphics library"
        HOMEPAGE_URL "https://github.com/yang1206/prographics"
        LANGUAGES CXX
)

# 设置CMake选项
option(BUILD_SHARED_LIBS "Build shared libraries" ON)
option(PROGRAPHICS_BUILD_EXAMPLES "Build ProGraphics examples" ON)
option(PROGRAPHICS_BUILD_BENCHMARKS "Build the ProGraphics automation and benchmark runner" OFF)
option(PROGRAPHICS_BUILD_TESTS "Build ProGraphics regression tests" OFF)
option(PROGRAPHICS_INSTALL "Install ProGraphics targets" ${PROJECT_IS_TOP_LEVEL})

# 设置CMake变量
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# 设置输出目录
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
option(PROGRAPHICS_ENABLE_SVG "Enable SVG export when Qt SVG is installed" ON)

# 查找依赖
find_package(QT NAMES Qt6 Qt5 REQUIRED COMPONENTS Widgets OpenGLWidgets OpenGL)
find_package(Qt${QT_VERSION_MAJOR} REQUIRED COMPONENTS Widgets OpenGLWidgets OpenGL)

# 收集源文件 - 修改方式收集所有需要的文件
# 跟踪新增静态快照源码，已有构建目录也能在源码集合改变后重新配置。
file(GLOB_RECURSE PROGRAPHICS_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
)

file(GLOB_RECURSE PROGRAPHICS_HEADERS CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/include/prographics/*.h"
)

# 明确列出带有Q_OBJECT宏的头文件
set(WRAPPED_HEADER_FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/include/prographics/charts/base/gl_widget.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/prographics/charts/prpd/prpd.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/include/prographics/utils/orbit_controls.h"
)

# 为带有Q_OBJECT的类创建专用实现文件
set(MOC_IMPLEMENTATION_DIR "${CMAKE_CURRENT_BINARY_DIR}/moc_impl")
file(MAKE_DIRECTORY ${MOC_IMPLEMENTATION_DIR})

set(MOC_SOURCES)
foreach (HEADER_PATH ${WRAPPED_HEADER_FILES})
    get_filename_component(HEADER_NAME ${HEADER_PATH} NAME_WE)
    set(IMPL_FILE "${MOC_IMPLEMENTATION_DIR}/${HEADER_NAME}_moc_impl.cpp")
    file(WRITE ${IMPL_FILE} "#include \"${HEADER_PATH}\"\n")
    list(APPEND MOC_SOURCES ${IMPL_FILE})
endforeach ()

# 添加到源文件列表
list(APPEND PROGRAPHICS_SOURCES ${MOC_SOURCES})

# 创建库目标
if (BUILD_SHARED_LIBS)
    add_library(ProGraphics SHARED ${PROGRAPHICS_SOURCES} ${PROGRAPHICS_HEADERS})
    target_compile_definitions(ProGraphics
            PRIVATE
            ProGraphics_EXPORTS  # 确保使用与export.h匹配的宏名称
            PROGRAPHICS_EXPORTS  # 添加这个以确保兼容性
            PUBLIC
            PROGRAPHICS_SHARED
            PUBLIC
            QT_SHARED
    )
    if (MSVC)
        set_target_properties(ProGraphics PROPERTIES
                WINDOWS_EXPORT_ALL_SYMBOLS ON
        )
    endif ()
else ()
    add_library(ProGraphics STATIC ${PROGRAPHICS_SOURCES} ${PROGRAPHICS_HEADERS})
endif ()

set_target_properties(ProGraphics PROPERTIES
        AUTOMOC ON
        AUTORCC ON
        AUTOUIC ON
)


add_library(ProGraphics::ProGraphics ALIAS ProGraphics)

# 生成导出头文件
include(GenerateExportHeader)
generate_export_header(ProGraphics
        BASE_NAME PROGRAPHICS
        EXPORT_FILE_NAME ${CMAKE_CURRENT_BINARY_DIR}/include/prographics/prographics_export.h
)

# 设置目标属性
target_include_directories(ProGraphics
        PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:include>
        PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_BINARY_DIR}
)

if (PROGRAPHICS_INSTALL)
    install(
            FILES
            ${CMAKE_CURRENT_BINARY_DIR}/include/prographics/prographics_export.h
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/prographics
    )
endif ()

# 设置编译选项
target_compile_features(ProGraphics PUBLIC cxx_std_20)

# 编译器特定配置
if (MSVC)
    target_compile_options(ProGraphics
            PRIVATE
            /W4             # 警告级别
            /Zc:__cplusplus # 启用正确的 __cplusplus 宏
            /utf-8          # 使用 UTF-8 编码
    )
elseif (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(ProGraphics
            PRIVATE
            -Wall
            -Wextra
            -Wpedantic
            -fPIC
    )
endif ()

# 设置调试信息
target_compile_options(ProGraphics PRIVATE
        $<$<CONFIG:Debug>:
        $<$<CXX_COMPILER_ID:MSVC>:/Zi>
        $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-g>
        >
)

# 链接Qt库
target_link_libraries(ProGraphics
        PUBLIC
        Qt${QT_VERSION_MAJOR}::Widgets
        Qt${QT_VERSION_MAJOR}::OpenGL
        Qt${QT_VERSION_MAJOR}::OpenGLWidgets
)

# PNG、PDF 和打印绘制只使用 QtGui。保留未安装 Qt SVG 的旧版构建环境。
set(PROGRAPHICS_HAS_SVG OFF)
if (PROGRAPHICS_ENABLE_SVG)
    find_package(Qt6Svg ${Qt6Core_VERSION} EXACT QUIET HINTS "${Qt6_DIR}/../Qt6Svg")
    if (TARGET Qt6::Svg)
        target_link_libraries(ProGraphics PRIVATE Qt6::Svg)
        target_compile_definitions(ProGraphics PRIVATE PROGRAPHICS_HAS_SVG)
        set(PROGRAPHICS_HAS_SVG ON)
    else ()
        message(STATUS "Qt SVG unavailable, building PNG and PDF export only")
    endif ()
endif ()

# 平台特定链接
if (MSVC)
    target_link_libraries(ProGraphics PUBLIC opengl32)
elseif (UNIX AND NOT APPLE)
    target_link_libraries(ProGraphics PUBLIC GL)
endif ()

# 安装配置
if (PROGRAPHICS_INSTALL)
    include(GNUInstallDirs)
    include(CMakePackageConfigHelpers)
    install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/third_party/implot/LICENSE
            DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/ProGraphics RENAME ImPlot-LICENSE.txt)

    # 安装头文件
    install(
            DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/include/prographics
            DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )

    # 安装库文件
    install(
            TARGETS ProGraphics
            EXPORT ProGraphicsTargets
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
            INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
    )

    # 导出目标
    install(
            EXPORT ProGraphicsTargets
            FILE ProGraphicsTargets.cmake
            NAMESPACE ProGraphics::
            DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ProGraphics
    )

    # 生成版本文件
    write_basic_package_version_file(
            "${CMAKE_CURRENT_BINARY_DIR}/ProGraphicsConfigVersion.cmake"
            VERSION ${PROJECT_VERSION}
            COMPATIBILITY SameMajorVersion
    )

    # 配置Config文件
    configure_package_config_file(
            "${CMAKE_CURRENT_SOURCE_DIR}/cmake/ProGraphicsConfig.cmake.in"
            "${CMAKE_CURRENT_BINARY_DIR}/ProGraphicsConfig.cmake"
            INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ProGraphics
    )

    # 安装配置文件
    install(
            FILES
            "${CMAKE_CURRENT_BINARY_DIR}/ProGraphicsConfig.cmake"
            "${CMAKE_CURRENT_BINARY_DIR}/ProGraphicsConfigVersion.cmake"
            DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/ProGraphics
    )
endif ()

# 自动验收和示例中心共用页面，可独立选择入口。
if (PROGRAPHICS_BUILD_EXAMPLES OR PROGRAPHICS_BUILD_BENCHMARKS)
    add_subdirectory(examples)
endif ()
if (PROGRAPHICS_BUILD_BENCHMARKS)
    add_subdirectory(benchmarks)
endif ()

# 数值与选区回归均无需 OpenGL 上下文。
if (PROGRAPHICS_BUILD_TESTS)
    enable_testing()
    add_executable(ProGraphicsLineLayoutTests tests/line_chart_layout_tests.cpp)
    target_link_libraries(ProGraphicsLineLayoutTests PRIVATE ProGraphics::ProGraphics)
    if (MSVC)
        target_compile_options(ProGraphicsLineLayoutTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.LineLayout COMMAND ProGraphicsLineLayoutTests)
    if (WIN32)
        set_tests_properties(ProGraphics.LineLayout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
    else ()
        set_tests_properties(ProGraphics.LineLayout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif ()
    add_executable(ProGraphicsTextAtlasTests tests/coordinate_text_atlas_tests.cpp)
    target_include_directories(ProGraphicsTextAtlasTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(ProGraphicsTextAtlasTests PRIVATE ProGraphics::ProGraphics)
    if (MSVC)
        target_compile_options(ProGraphicsTextAtlasTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.TextAtlas COMMAND ProGraphicsTextAtlasTests)
    if (WIN32)
        # Windows offscreen 插件没有系统字体数据库；字形像素回归使用原生字体后端，不显示窗口。
        set_tests_properties(ProGraphics.TextAtlas PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
    else ()
        set_tests_properties(ProGraphics.TextAtlas PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif ()
    add_executable(ProGraphicsLinearTicksTests tests/linear_ticks_tests.cpp)
    target_include_directories(ProGraphicsLinearTicksTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(ProGraphicsLinearTicksTests PRIVATE Qt${QT_VERSION_MAJOR}::Gui)
    add_test(NAME ProGraphics.LinearTicks COMMAND ProGraphicsLinearTicksTests)
    add_executable(ProGraphicsLineChartTests tests/line_chart_tests.cpp)
    target_link_libraries(ProGraphicsLineChartTests PRIVATE ProGraphics::ProGraphics)
    if (MSVC)
        target_compile_options(ProGraphicsLineChartTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.LineChart COMMAND ProGraphicsLineChartTests)
    add_executable(ProGraphicsLineStreamTests tests/line_stream_tests.cpp)
    target_link_libraries(ProGraphicsLineStreamTests PRIVATE ProGraphics::ProGraphics)
    if (MSVC)
        target_compile_options(ProGraphicsLineStreamTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.LineStream COMMAND ProGraphicsLineStreamTests)
    set_tests_properties(ProGraphics.LineStream PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(ProGraphicsPixelExtremaTests tests/pixel_extrema_tests.cpp)
    target_include_directories(ProGraphicsPixelExtremaTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(ProGraphicsPixelExtremaTests PRIVATE ProGraphics::ProGraphics)
    if (MSVC)
        target_compile_options(ProGraphicsPixelExtremaTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.PixelExtrema COMMAND ProGraphicsPixelExtremaTests)
    set_tests_properties(ProGraphics.PixelExtrema PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(ProGraphicsLineInteractionTests tests/line_interaction_tests.cpp)
    target_link_libraries(ProGraphicsLineInteractionTests PRIVATE ProGraphics::ProGraphics)
    if (MSVC)
        target_compile_options(ProGraphicsLineInteractionTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.LineInteraction COMMAND ProGraphicsLineInteractionTests)
    set_tests_properties(ProGraphics.LineInteraction PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(ProGraphicsChartExportTests tests/chart_export_tests.cpp)
    target_link_libraries(ProGraphicsChartExportTests PRIVATE ProGraphics::ProGraphics)
    if (PROGRAPHICS_HAS_SVG)
        target_link_libraries(ProGraphicsChartExportTests PRIVATE Qt6::Svg)
        target_compile_definitions(ProGraphicsChartExportTests PRIVATE PROGRAPHICS_HAS_SVG)
    endif ()
    if (MSVC)
        target_compile_options(ProGraphicsChartExportTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.ChartExport COMMAND ProGraphicsChartExportTests)
    if (NOT WIN32)
        set_tests_properties(ProGraphics.ChartExport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif ()

    add_executable(ProGraphicsLineAxisTests tests/line_axis_tests.cpp)
    target_link_libraries(ProGraphicsLineAxisTests PRIVATE ProGraphics::ProGraphics)
    if (MSVC)
        target_compile_options(ProGraphicsLineAxisTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.LineAxis COMMAND ProGraphicsLineAxisTests)
    set_tests_properties(ProGraphics.LineAxis PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    if (WIN32)
        set_tests_properties(ProGraphics.LineChart PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=windows")
    else ()
        set_tests_properties(ProGraphics.LineChart PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif ()
    add_executable(ProGraphicsRangeTests tests/range_tests.cpp)
    set_target_properties(ProGraphicsRangeTests PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(ProGraphicsRangeTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_features(ProGraphicsRangeTests PRIVATE cxx_std_17)
    if (MSVC)
        target_compile_options(ProGraphicsRangeTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.Range COMMAND ProGraphicsRangeTests)

    add_executable(ProGraphicsPhaseTests tests/phase_tests.cpp)
    set_target_properties(ProGraphicsPhaseTests PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
    target_include_directories(ProGraphicsPhaseTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_features(ProGraphicsPhaseTests PRIVATE cxx_std_17)
    if (MSVC)
        target_compile_options(ProGraphicsPhaseTests PRIVATE /utf-8)
    endif ()
    add_test(NAME ProGraphics.Phase COMMAND ProGraphicsPhaseTests)

    add_executable(ProGraphicsOrbitControlsTests tests/orbit_controls_tests.cpp)
    target_link_libraries(ProGraphicsOrbitControlsTests PRIVATE ProGraphics::ProGraphics)
    add_test(NAME ProGraphics.OrbitControls COMMAND ProGraphicsOrbitControlsTests)
    set_tests_properties(ProGraphics.OrbitControls PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(ProGraphicsChartSelectionTests tests/chart_selection_tests.cpp)
    target_link_libraries(ProGraphicsChartSelectionTests PRIVATE ProGraphics::ProGraphics)
    add_test(NAME ProGraphics.ChartSelection COMMAND ProGraphicsChartSelectionTests)
    set_tests_properties(ProGraphics.ChartSelection PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(ProGraphicsThemeTests tests/chart_theme_tests.cpp)
    target_link_libraries(ProGraphicsThemeTests PRIVATE ProGraphics::ProGraphics)
    add_test(NAME ProGraphics.Theme COMMAND ProGraphicsThemeTests)
    set_tests_properties(ProGraphics.Theme PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(ProGraphicsPRPSLayoutTests tests/prps_layout_tests.cpp)
    target_link_libraries(ProGraphicsPRPSLayoutTests PRIVATE ProGraphics::ProGraphics)
    add_test(NAME ProGraphics.PRPSLayout COMMAND ProGraphicsPRPSLayoutTests)
    set_tests_properties(ProGraphics.PRPSLayout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    option(PROGRAPHICS_TEST_OPENGL "Run additional tests with a native OpenGL 4.1 context" OFF)
    if (PROGRAPHICS_TEST_OPENGL)
        add_test(NAME ProGraphics.ChartExportGL COMMAND ProGraphicsChartExportTests --gl)
        add_test(NAME ProGraphics.LineAxisGL COMMAND ProGraphicsLineAxisTests --gl)
        add_test(NAME ProGraphics.LineInteractionGL COMMAND ProGraphicsLineInteractionTests --gl)
        add_test(NAME ProGraphics.PixelExtremaGL COMMAND ProGraphicsPixelExtremaTests --gl)
        add_test(NAME ProGraphics.LineStreamGL COMMAND ProGraphicsLineStreamTests --gl)
        add_test(NAME ProGraphics.ThemeGL COMMAND ProGraphicsThemeTests --gl)
        add_test(NAME ProGraphics.ThemeGLShared COMMAND ProGraphicsThemeTests --gl --shared)
        add_test(NAME ProGraphics.ChartSelectionGL COMMAND ProGraphicsChartSelectionTests --gl)
        add_test(NAME ProGraphics.PRPSLayoutGL COMMAND ProGraphicsPRPSLayoutTests --gl)
    endif ()
endif ()

# 旧的专项基准仍可单独构建，不注册为 CTest 用例。
if (PROGRAPHICS_BUILD_BENCHMARKS OR PROGRAPHICS_BUILD_TESTS)
    add_executable(ProGraphicsStreamBenchmark EXCLUDE_FROM_ALL tests/line_stream_benchmark.cpp)
    target_link_libraries(ProGraphicsStreamBenchmark PRIVATE ProGraphics::ProGraphics)
    if (MSVC)
        target_compile_options(ProGraphicsStreamBenchmark PRIVATE /utf-8)
    endif ()
    add_executable(ProGraphicsCursorBenchmark EXCLUDE_FROM_ALL tests/cursor_benchmark.cpp)
    target_link_libraries(ProGraphicsCursorBenchmark PRIVATE ProGraphics::ProGraphics)
    if (MSVC)
        target_compile_options(ProGraphicsCursorBenchmark PRIVATE /utf-8)
    endif ()
    # Manual, hardware-dependent measurement. Keep it outside the pass/fail test suite.
    add_executable(ProGraphicsBenchmark EXCLUDE_FROM_ALL tests/chart_benchmark.cpp)
    target_link_libraries(ProGraphicsBenchmark PRIVATE ProGraphics::ProGraphics)
    if(MSVC)
        target_compile_options(ProGraphicsBenchmark PRIVATE /utf-8)
    endif()
endif ()
