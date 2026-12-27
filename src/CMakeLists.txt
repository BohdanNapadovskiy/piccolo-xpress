set(PICCOLO_CORE_SOURCES
        model/analyte_catalog.hpp
        model/analyte_catalog.cpp
        model/astm_records.hpp
        model/lab_result.hpp
)
add_library(piccolo_core STATIC ${PICCOLO_CORE_SOURCES})
target_include_directories(piccolo_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(piccolo_core PRIVATE piccolo_warnings)