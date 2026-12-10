# The Windows part of PinesyEngineCheck.cmake. It prints nothing when
# everything is there, and otherwise the packages to install.
#
# CROSS is empty in an MSYS2 UCRT64 shell. For a cross-build it is the
# compiler's prefix, and the build host also needs a compiler of its own.

# MSYS2 and Fedora have no common file search, so each part names its
# package here: "<program>|<package>".
if(CROSS)
	set(_system "Fedora")
	set(_install "sudo dnf install")
	set(_programs
		"${CROSS}gcc|mingw64-gcc"
		"${CROSS}g++|mingw64-gcc-c++"
		"${CROSS}pkg-config|mingw64-pkg-config"
		"gcc|gcc"
		"g++|gcc-c++"
		"make|make"
		"ninja|ninja-build"
		"python3|python3"
		"git|git")
	set(_pkg_config "${CROSS}pkg-config")
	set(_modules "glib-2.0|mingw64-glib2" "libfdt|mingw64-libfdt" "zlib|mingw64-zlib")
else()
	set(_system "MSYS2")
	set(_install "pacman -S")
	set(_prefix "mingw-w64-ucrt-x86_64-")
	set(_programs
		"gcc|${_prefix}gcc"
		"g++|${_prefix}gcc"
		"pkg-config|${_prefix}pkgconf"
		"ccache|${_prefix}ccache"
		"make|make"
		"ninja|${_prefix}ninja"
		"python3|${_prefix}python"
		"git|git"
		"diff|diffutils")
	set(_pkg_config "pkg-config")
	set(_modules "glib-2.0|${_prefix}glib2" "libfdt|${_prefix}dtc" "zlib|${_prefix}zlib")
endif()

set(_missing "")
set(_packages "")

foreach(_entry IN LISTS _programs)
	string(REPLACE "|" ";" _entry "${_entry}")
	list(GET _entry 0 _program)
	list(GET _entry 1 _package)
	unset(_found CACHE)
	find_program(_found NAMES ${_program})
	if(NOT _found)
		list(APPEND _missing "${_program}: ${_package}")
		list(APPEND _packages "${_package}")
	endif()
endforeach()

# a cross-build links the DLL with the static thread library, which
# Fedora packages apart
if(CROSS)
	unset(_found CACHE)
	find_program(_found NAMES ${CROSS}gcc)
	if(_found)
		execute_process(COMMAND ${_found} -print-file-name=libwinpthread.a
			OUTPUT_VARIABLE _library OUTPUT_STRIP_TRAILING_WHITESPACE)
		if(_library STREQUAL "libwinpthread.a")
			list(APPEND _missing "libwinpthread.a: mingw64-winpthreads-static")
			list(APPEND _packages "mingw64-winpthreads-static")
		endif()
	endif()
endif()

# the libraries QEMU links, when pkg-config is there to ask
unset(_found CACHE)
find_program(_found NAMES ${_pkg_config})
if(_found)
	foreach(_entry IN LISTS _modules)
		string(REPLACE "|" ";" _entry "${_entry}")
		list(GET _entry 0 _module)
		list(GET _entry 1 _package)
		execute_process(COMMAND ${_found} --exists ${_module} RESULT_VARIABLE _result)
		if(NOT _result EQUAL 0)
			list(APPEND _missing "${_module} development files: ${_package}")
			list(APPEND _packages "${_package}")
		endif()
	endforeach()
endif()

if(_missing)
	list(REMOVE_DUPLICATES _packages)
	list(JOIN _missing "\n  " _text)
	list(JOIN _packages " " _list)
	message(NOTICE "Install these ${_system} packages:\n  ${_text}\n\n  ${_install} ${_list}")
endif()
