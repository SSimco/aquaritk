file(MAKE_DIRECTORY "${CHECK_DIR}")

file(WRITE "${CHECK_DIR}/xx.po" [=[
msgid ""
msgstr ""
"Content-Type: text/plain; charset=UTF-8\n"

#, c++-format
msgid "Save {0}"
msgstr "Save {1}"
]=])
execute_process(COMMAND "${COMPILER}" test_catalog "${CHECK_DIR}/invalid.cpp" "${CHECK_DIR}/xx.po"
                ERROR_VARIABLE error RESULT_VARIABLE result)
if(result EQUAL 0 OR NOT error MATCHES "xx.po:6:.*unknown format argument")
    message(FATAL_ERROR "The generator must reject an undeclared format argument with its source line. Got ${error}")
endif()

file(WRITE "${CHECK_DIR}/xx.po" [=[
msgid ""
msgstr ""
"Content-Type: text/plain; charset=UTF-8\n"
"Plural-Forms: nplurals=2; plural=n > ;\n"
]=])
execute_process(COMMAND "${COMPILER}" test_catalog "${CHECK_DIR}/invalid.cpp" "${CHECK_DIR}/xx.po"
                ERROR_VARIABLE error RESULT_VARIABLE result)
if(result EQUAL 0 OR NOT error MATCHES "xx.po:1:.*Expected a number")
    message(FATAL_ERROR "The generator must reject malformed plural rules. Got ${error}")
endif()
