# Writes a C++ file that holds the build's version, as `git describe` gives
# it, for the log's first lines (src/Core/Src/UnMisc.cpp). It runs at every
# build, and rewrites the file only when the version changed, so that only
# that file is compiled again.
#
#   cmake -DSOURCE=<source dir> -DOUTPUT=<file.cpp> -P version.cmake
#
# Without git, or outside a clone, the version is "unknown".

set(_version "unknown")
find_program(_git git)
if(_git)
	execute_process(
		COMMAND "${_git}" describe --tags --always --dirty
		WORKING_DIRECTORY "${SOURCE}"
		OUTPUT_VARIABLE _described
		OUTPUT_STRIP_TRAILING_WHITESPACE
		RESULT_VARIABLE _result
		ERROR_QUIET)
	if(_result EQUAL 0 AND NOT _described STREQUAL "")
		set(_version "${_described}")
	endif()
endif()

file(WRITE "${OUTPUT}.new"
"// Written by cmake/version.cmake; not to be edited.\n"
"extern const char GDefiantVersion[] = \"${_version}\";\n")
file(COPY_FILE "${OUTPUT}.new" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.new")
