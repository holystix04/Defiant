# Writes a C++ file that holds the lines of a text file: the install
# manifest, which the executable carries (src/Install, PLAN.md M30). Blank
# lines and '#' comments are left out.
#
#   cmake -DINPUT=<list> -DOUTPUT=<file.cpp> -DNAME=<C++ name> -DLABEL=<text> -P embed_lines.cmake
#
# gives `NAME[]`, the lines up to a NULL, and `NAME##Name`, LABEL.

file(STRINGS "${INPUT}" _lines ENCODING UTF-8)
set(_body "")
foreach(_line IN LISTS _lines)
	if(_line STREQUAL "" OR _line MATCHES "^#")
		continue()
	endif()
	string(REPLACE "\\" "\\\\" _line "${_line}")
	string(REPLACE "\"" "\\\"" _line "${_line}")
	string(APPEND _body "\t\"${_line}\",\n")
endforeach()

get_filename_component(_input_name "${INPUT}" NAME)
file(WRITE "${OUTPUT}.new"
"// Written by cmake/embed_lines.cmake from config/${_input_name}; not to be edited.\n"
"extern const char* const ${NAME}Name = \"${LABEL}\";\n"
"extern const char* const ${NAME}[] =\n"
"{\n"
"${_body}"
"\t0,\n"
"};\n")
file(COPY_FILE "${OUTPUT}.new" "${OUTPUT}" ONLY_IF_DIFFERENT)
file(REMOVE "${OUTPUT}.new")
