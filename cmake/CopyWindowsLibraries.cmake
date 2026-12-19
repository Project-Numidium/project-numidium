# SPDX-License-Identifier: GPL-3.0-or-later
file(GLOB libraries "${BIN}/*.dll")
# The upstream SDK also ships the old runtimes. Numidium uses Luau and SDL3.
list(FILTER libraries EXCLUDE REGEX "/(lua51|SDL2(_image)?)d?\\.dll$")
if(NOT libraries)
    message(FATAL_ERROR "No Windows runtime libraries found in ${BIN}")
endif()
file(COPY ${libraries} DESTINATION "${OUTPUT}")
