add_library(openmw-network STATIC
    actor.hpp
    actorprotocol.hpp
    door.hpp
    doorprotocol.hpp
    protocol.hpp
    server.cpp
    server.hpp
    worldsession.cpp
    worldsession.hpp
)
target_link_libraries(openmw-network PRIVATE ${OPENMW_NETWORK_BACKEND})
