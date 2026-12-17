# Writes the Zensical configuration with the API navigation.
# Run with -P, setting TEMPLATE, NAVIGATION, REPOSITORY, SOURCE_DIR and OUTPUT.
file(READ "${NAVIGATION}" AQR_API_NAVIGATION)
set(AQR_SOURCE_DIR "${SOURCE_DIR}")
string(STRIP "${AQR_API_NAVIGATION}" AQR_API_NAVIGATION)
set(AQR_REPOSITORY_SETTINGS "")
if(REPOSITORY)
    set(AQR_REPOSITORY_SETTINGS "repo_url = \"${REPOSITORY}\"\nedit_uri = \"edit/main/docs/pages/\"")
endif()
configure_file("${TEMPLATE}" "${OUTPUT}" @ONLY)
