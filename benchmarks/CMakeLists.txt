# 保留控制台输出，便于脚本获取帮助、错误信息及退出码。
add_executable(ProGraphicsBenchmarks
        main.cpp
        line_chart_acceptance.cpp line_chart_acceptance.h
)
target_link_libraries(ProGraphicsBenchmarks PRIVATE ProGraphicsExamplePages)
