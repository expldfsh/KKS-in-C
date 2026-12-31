cmake_minimum_required(VERSION 3.23)
# A previously launched viewer may have private preferences beside it.
# Name every entry explicitly so a reused install directory is safe to package.
set(files
  KKS-in-C.exe README.md README.zh-CN.md
  LICENSE SOURCES.md SOURCES.zh-CN.md
  licenses/SDL3.txt licenses/miniz.txt licenses/stb-LICENSE licenses/ZZZ-in-C.txt)
foreach(name IN LISTS files)
  if(NOT EXISTS "${root}/${name}")
    message(FATAL_ERROR "Missing portable file: ${name}")
  endif()
endforeach()
file(STRINGS "${root}/KKS-in-C.exe" paths REGEX "[A-Za-z]:[/\\\\][Uu]sers[/\\\\]" LIMIT_COUNT 1)
if(paths)
  message(FATAL_ERROR "Private build path in executable")
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar cf KKS-in-C-win-x64.zip --format=zip -- ${files}
  WORKING_DIRECTORY "${root}" COMMAND_ERROR_IS_FATAL ANY)
