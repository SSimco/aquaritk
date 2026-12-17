# Writes the Zensical configuration with the API navigation.
# Run with -P, setting TEMPLATE, NAVIGATION, REPOSITORY, SITE_URL, SOURCE_DIR and OUTPUT.
file(READ "${NAVIGATION}" AQR_API_NAVIGATION)
set(AQR_SOURCE_DIR "${SOURCE_DIR}")
string(STRIP "${AQR_API_NAVIGATION}" AQR_API_NAVIGATION)
set(AQR_SITE_SETTINGS "")
if(SITE_URL)
    string(APPEND AQR_SITE_SETTINGS "site_url = \"${SITE_URL}\"\n")
endif()
if(REPOSITORY)
    string(APPEND AQR_SITE_SETTINGS "repo_url = \"${REPOSITORY}\"\nedit_uri = \"edit/main/docs/pages/\"")
endif()
configure_file("${TEMPLATE}" "${OUTPUT}" @ONLY)
