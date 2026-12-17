file(GLOB_RECURSE doc_snippets CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
foreach(source IN LISTS doc_snippets)
    cmake_path(RELATIVE_PATH source BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" OUTPUT_VARIABLE relative)

    if(relative MATCHES "^servo/" AND NOT AQR_WITH_SERVO)
        continue()
    endif()

    cmake_path(REMOVE_EXTENSION relative)
    string(REPLACE "/" "_" name "${relative}")
    aqr_add_example(doc_${name} "${source}")
    target_link_libraries(doc_${name} PRIVATE aqr::aqr)

    if(relative MATCHES "^servo/")
        target_link_libraries(doc_${name} PRIVATE aqr::web_servo)
    endif()

    file(STRINGS "${source}" imports_inspect REGEX "^import aqr\\.inspect;")
    if(imports_inspect)
        target_link_libraries(doc_${name} PRIVATE aqr::inspect)
    endif()
endforeach()
