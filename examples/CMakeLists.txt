# 两个入口直接链接相同的页面对象和源码资源，避免静态库链接时丢弃 Qt 资源。
add_library(ProGraphicsExamplePages OBJECT
        gallery_application.h
        mainwindow.cpp mainwindow.h
        demo_page.cpp demo_page.h
        chart_export_dialog.cpp chart_export_dialog.h chart_print_page.h
        line_chart_demo.cpp line_chart_demo.h
        line_link_demo.cpp line_axis_demo.cpp
        panel_page.cpp panel_data.h
        phase_demo.cpp phase_demo.h prps_style_controls.h
        offline_demo.cpp offline_demo.h
        stress_test_dialog.cpp stress_test_dialog.h
)
target_include_directories(ProGraphicsExamplePages PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ProGraphicsExamplePages PUBLIC ProGraphics::ProGraphics)
target_compile_definitions(ProGraphicsExamplePages PUBLIC
        PROGRAPHICS_IMPORTS
        PROGRAPHICS_EXAMPLE_BUILD_TYPE="$<CONFIG>"
)
if (MSVC)
    target_compile_options(ProGraphicsExamplePages PUBLIC /W4 /utf-8)
endif ()
if (WIN32)
    target_link_libraries(ProGraphicsExamplePages PUBLIC psapi)
endif ()

find_package(Qt6PrintSupport ${Qt6Core_VERSION} EXACT QUIET HINTS "${Qt6_DIR}/../Qt6PrintSupport")
if (TARGET Qt6::PrintSupport)
    target_link_libraries(ProGraphicsExamplePages PUBLIC Qt6::PrintSupport)
    target_compile_definitions(ProGraphicsExamplePages PRIVATE PROGRAPHICS_EXAMPLE_PRINT)
endif ()

qt_add_resources(ProGraphicsExamplePages gallery_sources
        PREFIX "/examples"
        FILES demo_page.cpp demo_page.h line_chart_demo.cpp line_chart_demo.h phase_demo.h
              panel_page.cpp panel_data.h line_link_demo.cpp line_axis_demo.cpp
              offline_demo.cpp phase_demo.cpp prps_style_controls.h stress_test_dialog.cpp)

if (PROGRAPHICS_BUILD_EXAMPLES)
    qt_add_executable(ProGraphicsExamples MANUAL_FINALIZATION main.cpp)
    target_link_libraries(ProGraphicsExamples PRIVATE ProGraphicsExamplePages)
    qt_finalize_executable(ProGraphicsExamples)
endif ()

# 保留旧脚本使用的独立八通道工具，常规构建只生成选中的主程序。
add_executable(ProGraphicsPanels EXCLUDE_FROM_ALL panel_demo.cpp)
target_link_libraries(ProGraphicsPanels PRIVATE ProGraphics::ProGraphics)
target_compile_definitions(ProGraphicsPanels PRIVATE PROGRAPHICS_IMPORTS)
