# SPDX-License-Identifier: GPL-3.0-or-later
# Only the optional legacy fixture comparisons deserialize OSG snapshots.
file(GLOB plugins "${BIN}/*.dll")
if(NOT WITH_FIXTURES)
    list(FILTER plugins EXCLUDE REGEX "/osgdb_(osgd?|serializers_.*)\\.dll$")
endif()
if(NOT plugins)
    message(FATAL_ERROR "No asset plugins found in ${BIN}")
endif()
file(COPY ${plugins} DESTINATION "${OUTPUT}")
