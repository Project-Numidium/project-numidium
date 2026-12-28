# Only static legacy component tests use the OSG fixture serializers.
# OSGPlugins_LIB_DIR may point to the directory containing osgdb_osg and osgdb_serializers_osg.

include(LibFindMacros)
include(Findosg_functions)

if (NOT OSGPlugins_LIB_DIR)
    unset(OSGPlugins_LIB_DIR)
    foreach(OSGDB_LIB ${OSGDB_LIBRARY})
        # Skip library type names
        if(EXISTS ${OSGDB_LIB} AND NOT IS_DIRECTORY ${OSGDB_LIB})
            get_filename_component(OSG_LIB_DIR ${OSGDB_LIB} DIRECTORY)
            list(APPEND OSGPlugins_LIB_DIR "${OSG_LIB_DIR}/osgPlugins-${OPENSCENEGRAPH_VERSION}")
        endif()
    endforeach(OSGDB_LIB)
    if (WIN32)
        set(OSGPlugins_BIN_DIR ${OSGPlugins_LIB_DIR})
        list(TRANSFORM OSGPlugins_BIN_DIR REPLACE lib bin)
        list(APPEND OSGPlugins_LIB_DIR ${OSGPlugins_BIN_DIR})
    endif ()
endif()

if (NOT OSGPlugins_LIB_DIR)
    set(_mode WARNING)
    if (OSGPlugins_FIND_REQUIRED)
        set(_mode FATAL_ERROR)
    endif()
    message(${_mode} "OSGPlugins_LIB_DIR variable must be set")
endif()

foreach(_library ${OSGPlugins_FIND_COMPONENTS})
    string(TOUPPER ${_library} _library_uc)
    set(_component OSGPlugins_${_library})

    # On some systems, notably Debian and Ubuntu, the OSG plugins do not have
    # the usual "lib" prefix. We temporarily add the empty string to the list
    # of prefixes CMake searches for (via osg_find_library) to support these systems.
    set(_saved_lib_prefix "${CMAKE_FIND_LIBRARY_PREFIXES}") # save CMAKE_FIND_LIBRARY_PREFIXES
    list(APPEND CMAKE_FIND_LIBRARY_PREFIXES "") # search libraries with no prefix
    set(_saved_lib_suffix "${CMAKE_FIND_LIBRARY_SUFFIXES}")
    if(WIN32)
        # find_library isn't supposed to find DLLs, it's supposed to find their import libraries, but these are modules, so don't have import libraries
        list(APPEND CMAKE_FIND_LIBRARY_SUFFIXES ".dll")
    endif()
    set(${_library_uc}_DIR ${OSGPlugins_LIB_DIR}) # to help function osg_find_library
    osg_find_library(${_library_uc} ${_library}) # find it into ${_library_uc}_LIBRARIES
    set(CMAKE_FIND_LIBRARY_PREFIXES "${_saved_lib_prefix}") # restore prefix
    set(CMAKE_FIND_LIBRARY_SUFFIXES "${_saved_lib_suffix}")

    if (${_library_uc}_LIBRARIES)
        set(${_component}_LIBRARY ${${_library_uc}_LIBRARIES}) # fake as if we call find_library
    else()
        set(${_component}_LIBRARY ${_component}_LIBRARY-NOTFOUND)
    endif()

    list(APPEND OSGPlugins_PROCESS_LIBS ${_component}_LIBRARY)
endforeach()

libfind_process(OSGPlugins)
