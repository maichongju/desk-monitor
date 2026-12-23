# The web pages (web/*.html) compiled in as bytes, so the simulator runs from any folder and the board carries them in flash.
# Including this sets DASH_WEB_SOURCES: two C files in the current binary directory (web_page, printer_setup_page).
set(DASH_WEB_SOURCES)
function(dash_web_page html symbol file)
  file(READ ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../web/${html} hex HEX)
  string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
  file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/${file}.tmp
       "const unsigned char ${symbol}[] = {${bytes}0};
const unsigned long ${symbol}_len = sizeof ${symbol} - 1;
")
  file(COPY_FILE ${CMAKE_CURRENT_BINARY_DIR}/${file}.tmp ${CMAKE_CURRENT_BINARY_DIR}/${file} ONLY_IF_DIFFERENT)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../web/${html})
  set(DASH_WEB_SOURCES ${DASH_WEB_SOURCES} ${CMAKE_CURRENT_BINARY_DIR}/${file} PARENT_SCOPE)
endfunction()
dash_web_page(index.html web_page web_page.c)
dash_web_page(printer-setup.html printer_setup_page printer_page.c)
