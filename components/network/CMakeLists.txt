add_library(openmw-network STATIC
    actor.hpp
    actorprotocol.hpp
    character.hpp
    characterprotocol.hpp
    client.cpp
    client.hpp
    content.cpp
    content.hpp
    door.hpp
    doorprotocol.hpp
    identity.cpp
    identity.hpp
    identityprotocol.hpp
    protocol.hpp
    scripting/bundle.cpp
    scripting/bundle.hpp
    scripting/call.hpp
    scripting/runtime.cpp
    scripting/runtime.hpp
    scripting/signal.cpp
    scripting/signal.hpp
    server.cpp
    server.hpp
    session.cpp
    session.hpp
    worldsession.cpp
    worldsession.hpp
    worldstore.cpp
    worldstore.hpp
)
target_link_libraries(openmw-network PRIVATE components OpenSSL::SSL OpenSSL::Crypto ${OPENMW_NETWORK_BACKEND})
if(WIN32)
    target_link_libraries(openmw-network PRIVATE iphlpapi ws2_32)
endif()
