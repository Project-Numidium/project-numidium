# SPDX-License-Identifier: GPL-3.0-or-later
# Only the optional legacy fixture comparisons deserialize OSG snapshots.
file(GLOB plugins "${BIN}/*.dll")
list(FILTER plugins INCLUDE REGEX "/osgdb_(osgd?|serializers_.*)\\.dll$")
if(NOT plugins)
    message(FATAL_ERROR "No fixture serializers found in ${BIN}")
endif()
file(COPY ${plugins} DESTINATION "${OUTPUT}")
