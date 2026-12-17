find_package(Doxygen 1.11 QUIET)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(NOT DOXYGEN_FOUND OR NOT Python3_Interpreter_FOUND)
    return()
endif()

set(DOXYGEN_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/docs")
set(DOXYGEN_EXTENSION_MAPPING cppm=C++)
set(DOXYGEN_FILE_PATTERNS *.cppm)
set(DOXYGEN_RECURSIVE NO)
set(DOXYGEN_EXCLUDE "${PROJECT_SOURCE_DIR}/src/gfx/backend.cppm" "${PROJECT_SOURCE_DIR}/src/text/font_selection.cppm")
set(DOXYGEN_STRIP_FROM_PATH "${PROJECT_SOURCE_DIR}/src")
set(DOXYGEN_EXTRACT_ALL YES)
set(DOXYGEN_JAVADOC_AUTOBRIEF YES)
set(DOXYGEN_BUILTIN_STL_SUPPORT YES)
set(DOXYGEN_WARN_IF_UNDOCUMENTED NO)
set(DOXYGEN_GENERATE_HTML NO)
set(DOXYGEN_GENERATE_XML YES)
set(DOXYGEN_XML_PROGRAMLISTING NO)

set(docs_inputs "${PROJECT_SOURCE_DIR}/src/aqr.cppm")
foreach(layer IN ITEMS core a11y platform text image gfx gui layout widgets controls)
    list(APPEND docs_inputs "${PROJECT_SOURCE_DIR}/src/${layer}")
endforeach()

doxygen_add_docs(aqr_docs ${docs_inputs}
    WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
    COMMENT "Reading the AquariTK API with Doxygen")
add_custom_command(TARGET aqr_docs POST_BUILD
    COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/scripts/api_markdown.py" "${CMAKE_BINARY_DIR}/docs/xml" "${CMAKE_BINARY_DIR}/docs/api" "${CMAKE_BINARY_DIR}/docs/api-navigation.toml"
    COMMENT "Writing the API reference as Markdown")

find_program(AQR_ZENSICAL zensical)
if(NOT AQR_ZENSICAL)
    return()
endif()

set(AQR_DOCS_REPOSITORY_URL "" CACHE STRING "GitHub URL of the repository, for the site's edit buttons")
set(AQR_DOCS_SITE_URL "" CACHE STRING "URL the site is published at, for its 404 page, sitemap and canonical links")

set(site_source "${CMAKE_BINARY_DIR}/docs/zensical")
add_custom_target(aqr_site
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${site_source}"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/docs/pages" "${site_source}/pages"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${CMAKE_BINARY_DIR}/docs/api" "${site_source}/pages/api"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/docs/overrides" "${site_source}/overrides"
    COMMAND "${CMAKE_COMMAND}" -DTEMPLATE=${PROJECT_SOURCE_DIR}/docs/zensical.toml -DNAVIGATION=${CMAKE_BINARY_DIR}/docs/api-navigation.toml
        -DREPOSITORY=${AQR_DOCS_REPOSITORY_URL} -DSITE_URL=${AQR_DOCS_SITE_URL} -DSOURCE_DIR=${PROJECT_SOURCE_DIR}
        -DOUTPUT=${site_source}/zensical.toml -P "${PROJECT_SOURCE_DIR}/cmake/AquariTKSiteConfig.cmake"
    COMMAND "${AQR_ZENSICAL}" build --clean --strict --config-file "${site_source}/zensical.toml"
    WORKING_DIRECTORY "${CMAKE_BINARY_DIR}/docs"
    COMMENT "Building the documentation site with Zensical"
    VERBATIM)
add_dependencies(aqr_site aqr_docs)
