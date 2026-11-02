# Copies every non-system DLL that EXE needs (SDL2, libcurl and the libraries libcurl loads) next to
# it, so the program also starts from Explorer or PowerShell without the MSYS2 shell on PATH.
# Usage: cmake -DEXE=<path to exe> -DDEST=<folder> -DSEARCH=<folder with the DLLs> -P copy_dlls.cmake
cmake_policy(SET CMP0207 NEW)
file(GET_RUNTIME_DEPENDENCIES
  EXECUTABLES ${EXE}
  RESOLVED_DEPENDENCIES_VAR found
  UNRESOLVED_DEPENDENCIES_VAR missing
  DIRECTORIES ${SEARCH}
  PRE_EXCLUDE_REGEXES "^api-ms-" "^ext-ms-")
# Only the libraries from the MSYS2 folder travel with the exe; Windows' own DLLs stay where they are.
file(TO_CMAKE_PATH "${SEARCH}" search_dir)
foreach(dll IN LISTS found)
  file(TO_CMAKE_PATH "${dll}" path)
  if(path MATCHES "^${search_dir}/")
    file(COPY ${path} DESTINATION ${DEST})
  endif()
endforeach()
foreach(dll IN LISTS missing)
  if(dll MATCHES "^(lib|SDL|zlib)")
    message(WARNING "runtime library not found: ${dll}")
  endif()
endforeach()
