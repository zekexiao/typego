# 待办内置功能：存储与排序逻辑在 typego_core，这里只编译插件壳与界面。
add_library(todo_plugin STATIC
    TodoPlugin.cpp
    TodoWindow.cpp
    TodoCalendar.cpp
    TodoPopups.cpp
    TodoPriorities.cpp)
# 显式声明 TodoStore 依赖，保证静态链接时核心库排在待办插件之后。
target_link_libraries(todo_plugin PUBLIC typego_core)
target_compile_options(todo_plugin PRIVATE $<$<CXX_COMPILER_ID:MSVC>:/utf-8>)
