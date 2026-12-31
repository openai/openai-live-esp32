sdk_add_include_directories("${CMAKE_CURRENT_LIST_DIR}")
target_sources(app PRIVATE
    "${CMAKE_CURRENT_LIST_DIR}/view.c"
    "${CMAKE_CURRENT_LIST_DIR}/gt911.c")
