project (Components)

if(APPLE)
    set(BUNDLE_RESOURCES_DIR "${APP_BUNDLE_DIR}/Contents/Resources")
    set(NUMIDIUM_RESOURCES_ROOT ${BUNDLE_RESOURCES_DIR})
endif(APPLE)

# Version file
set (VERSION_RESOURCE_FILE_IN "${Numidium_SOURCE_DIR}/files/version.in")
set (VERSION_RESOURCE_FILE_RELATIVE "resources/version")
set (VERSION_CPP_FILE "components/version/version.cpp")

if (GIT_CHECKOUT)
    get_generator_is_multi_config(multi_config)
    add_custom_target (get-version
       BYPRODUCTS "${Numidium_BINARY_DIR}/${VERSION_CPP_FILE}"
       DEPENDS "${Numidium_SOURCE_DIR}/${VERSION_CPP_FILE}.in"
       COMMAND ${CMAKE_COMMAND}
            -DGIT_EXECUTABLE=${GIT_EXECUTABLE}
            -DNumidium_SOURCE_DIR=${Numidium_SOURCE_DIR}
            -DNumidium_BINARY_DIR=${Numidium_BINARY_DIR}
            -DVERSION_RESOURCE_FILE_IN=${VERSION_RESOURCE_FILE_IN}
            -DVERSION_RESOURCE_FILE_RELATIVE=${VERSION_RESOURCE_FILE_RELATIVE}
            -DVERSION_CPP_FILE_IN=${Numidium_SOURCE_DIR}/${VERSION_CPP_FILE}.in
            -DVERSION_CPP_FILE_OUT=${Numidium_BINARY_DIR}/${VERSION_CPP_FILE}.out
            -DNUMIDIUM_VERSION_MAJOR=${NUMIDIUM_VERSION_MAJOR}
            -DNUMIDIUM_VERSION_MINOR=${NUMIDIUM_VERSION_MINOR}
            -DNUMIDIUM_VERSION_RELEASE=${NUMIDIUM_VERSION_RELEASE}
            -DNUMIDIUM_LUA_API_REVISION=${NUMIDIUM_LUA_API_REVISION}
            -DNUMIDIUM_POSTPROCESSING_API_REVISION=${NUMIDIUM_POSTPROCESSING_API_REVISION}
            -DNUMIDIUM_VERSION=${NUMIDIUM_VERSION}
            -DNUMIDIUM_COPYRIGHT_YEAR=${NUMIDIUM_COPYRIGHT_YEAR}
            -DNUMIDIUM_DOC_BASEURL=${NUMIDIUM_DOC_BASEURL}
            -DMACROSFILE=${CMAKE_SOURCE_DIR}/cmake/NumidiumMacros.cmake
            "-DCMAKE_CONFIGURATION_TYPES=${CMAKE_CONFIGURATION_TYPES}"
            -Dgenerator_is_multi_config_var=${multi_config}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../cmake/GitVersion.cmake
        COMMAND ${CMAKE_COMMAND}
            -E copy_if_different ${Numidium_BINARY_DIR}/${VERSION_CPP_FILE}.out ${Numidium_BINARY_DIR}/${VERSION_CPP_FILE}
        VERBATIM)
else (GIT_CHECKOUT)
    configure_resource_file(${VERSION_RESOURCE_FILE_IN} ${Numidium_BINARY_DIR} ${VERSION_RESOURCE_FILE_RELATIVE})
    configure_file("${Numidium_SOURCE_DIR}/${VERSION_CPP_FILE}.in" "${Numidium_BINARY_DIR}/${VERSION_CPP_FILE}")
endif (GIT_CHECKOUT)

list (APPEND COMPONENT_FILES "${Numidium_BINARY_DIR}/${VERSION_CPP_FILE}")

# source files

add_component_dir (lua
    luastate scriptscontainer asyncpackage utilpackage vfspackage serialization configuration l10n storage utf8
    shapes/box inputactions inputevent yamlloader scripttracker luastateptr binding readonly sharedvalues
    callback mathbindings
    )
copy_resource_file("lua/util.lua" "${NUMIDIUM_RESOURCES_ROOT}" "resources/lua_libs/util.lua")

# Local worlds use the same player admission and scripts without a socket backend.
add_component_dir (network
    identity playerroster sessionscripts
    )

add_component_dir (navigation
    navigator pathgrid route steering
    )

add_component_dir (physics
    character characterworld kinematic navigation navigationloader query scenequery trianglemesh types worldqueries
    )

add_component_dir (physics scene)
add_component_dir (resource foreachcollisionobject)

add_component_dir (luav2/datatypes math vectors quaternion transform ray)

add_component_dir (luav2
    sessionrules gameidentity
    activation activationtypes actorstats bundle call content movement movementtypes inventory inventorytypes inventoryservice commerce crafting simulation weatherservice combat crime interaction morrowindactor dynamicrecords morrowindrecords object persistenceservice physicsservice recordcatalog recorddraft recordservice runtime script signal replication replicationservice world worldbindings
    )

# The client and the standalone server use the same trusted preparation code.
set(game_identity_file "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/game_identity.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${game_identity_file}")
file(READ "${game_identity_file}" game_identity)
configure_file(luav2/gameidentitydata.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/luav2/gameidentitydata.hpp" @ONLY)
set(session_file "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/oblivion/session.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${session_file}")
file(READ "${session_file}" oblivion_session)
set(opening_file "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/oblivion/opening.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${opening_file}")
file(READ "${opening_file}" oblivion_opening)
set(actor_file "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/oblivion/actors.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${actor_file}")
file(READ "${actor_file}" oblivion_actors)
set(appearance_file "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/oblivion/appearance.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${appearance_file}")
file(READ "${appearance_file}" oblivion_appearance)
configure_file(luav2/sessiondata.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/luav2/sessiondata.hpp" @ONLY)
set(TES3_DEFAULTS "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/content_defaults.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_DEFAULTS}")
file(READ "${TES3_DEFAULTS}" TES3_DEFAULTS_SOURCE)
set(MOVEMENT_RULES "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/movement.lua")
set(MORROWIND_MOVEMENT "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/locomotion.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MOVEMENT_RULES}" "${MORROWIND_MOVEMENT}")
file(READ "${MORROWIND_MOVEMENT}" MORROWIND_MOVEMENT_SOURCE)
file(READ "${MOVEMENT_RULES}" MOVEMENT_SOURCE)
configure_file(luav2/movementrules.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/luav2/movementrules.hpp" @ONLY)
set(ACTIVATION_SERVICE "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/activation.lua")
set(TES3_INVENTORY "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/inventory.lua")
set(TES3_EQUIPMENT "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/equipment.lua")
set(TES3_PLACEMENT "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/placement.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_INVENTORY}" "${TES3_EQUIPMENT}" "${TES3_PLACEMENT}")
file(READ "${TES3_PLACEMENT}" TES3_PLACEMENT_SOURCE)
file(READ "${TES3_EQUIPMENT}" TES3_EQUIPMENT_SOURCE)
file(READ "${TES3_INVENTORY}" TES3_INVENTORY_SOURCE)
configure_file(luav2/inventoryrules.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/luav2/inventoryrules.hpp" @ONLY)
set(TES3_TIME "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/time.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_TIME}")
file(READ "${TES3_TIME}" TES3_TIME_SOURCE)
set(signal_file "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/signal.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${signal_file}")
file(READ "${signal_file}" signal_source)
set(command_file "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/commands.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${command_file}")
file(READ "${command_file}" command_source)
set(projectiles_file "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/projectiles.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${projectiles_file}")
file(READ "${projectiles_file}" projectiles_source)
foreach(module IN ITEMS console weather_service weather_regions calendar simulation rest rest_recovery combat attacks targeting respawn magic magic_rules magic_detection progression level_rules ownership crime detection greetings)
    set(source "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/${module}.lua")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" ${module}_source)
endforeach()
foreach(module IN ITEMS weapons spells effects movement targets controller)
    set(source "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/combat/${module}.lua")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" combat_${module}_source)
endforeach()
configure_file(luav2/timerules.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/luav2/timerules.hpp" @ONLY)
set(TES3_CRAFTING "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/crafting.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_CRAFTING}")
file(READ "${TES3_CRAFTING}" TES3_CRAFTING_SOURCE)
set(TES3_CELL_NAMES "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/cell_names.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_CELL_NAMES}")
file(READ "${TES3_CELL_NAMES}" TES3_CELL_NAMES_SOURCE)
set(TES3_COMMERCE "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/commerce.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_COMMERCE}")
file(READ "${TES3_COMMERCE}" TES3_COMMERCE_SOURCE)
set(TES3_PERSUASION "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/dialogue/persuasion.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_PERSUASION}")
file(READ "${TES3_PERSUASION}" TES3_PERSUASION_SOURCE)
set(TES3_BARTER "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/dialogue/barter.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_BARTER}")
file(READ "${TES3_BARTER}" TES3_BARTER_SOURCE)
set(TES3_SERVICE_OFFERS "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/dialogue/service_offers.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_SERVICE_OFFERS}")
file(READ "${TES3_SERVICE_OFFERS}" TES3_SERVICE_OFFERS_SOURCE)
set(TES3_BARTER_STOCK "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/barter_stock.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_BARTER_STOCK}")
file(READ "${TES3_BARTER_STOCK}" TES3_BARTER_STOCK_SOURCE)
set(TES3_KEYWORDS "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/keywords.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_KEYWORDS}")
file(READ "${TES3_KEYWORDS}" TES3_KEYWORDS_SOURCE)

set(TES3_DISPOSITION "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/disposition.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_DISPOSITION}")
file(READ "${TES3_DISPOSITION}" TES3_DISPOSITION_SOURCE)
set(TES3_DIALOGUE_STATE "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/dialogue/state.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_DIALOGUE_STATE}")
file(READ "${TES3_DIALOGUE_STATE}" TES3_DIALOGUE_STATE_SOURCE)
set(PRIVATE_PAGES "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/private_pages.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${PRIVATE_PAGES}")
file(READ "${PRIVATE_PAGES}" PRIVATE_PAGES_SOURCE)
set(TES3_JOURNAL "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/dialogue/journal.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_JOURNAL}")
file(READ "${TES3_JOURNAL}" TES3_JOURNAL_SOURCE)
set(TES3_DIALOGUE_ENGINE "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/dialogue/engine.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_DIALOGUE_ENGINE}")
file(READ "${TES3_DIALOGUE_ENGINE}" TES3_DIALOGUE_ENGINE_SOURCE)
set(TES3_DIALOGUE_CONDITIONS "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/dialogue/conditions.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_DIALOGUE_CONDITIONS}")
file(READ "${TES3_DIALOGUE_CONDITIONS}" TES3_DIALOGUE_CONDITIONS_SOURCE)
set(TES3_DIALOGUE "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/dialogue.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TES3_DIALOGUE}")
file(READ "${TES3_DIALOGUE}" TES3_DIALOGUE_SOURCE)
set(TES3_ACTIVATION "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/activation.lua")
set(TES3_REACH "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/interaction_reach.lua")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${ACTIVATION_SERVICE}" "${TES3_ACTIVATION}" "${TES3_REACH}")
file(READ "${TES3_REACH}" TES3_REACH_SOURCE)
file(READ "${ACTIVATION_SERVICE}" ACTIVATION_SERVICE_SOURCE)
file(READ "${TES3_ACTIVATION}" TES3_ACTIVATION_SOURCE)
configure_file(luav2/activationrules.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/luav2/activationrules.hpp" @ONLY)
configure_file(luav2/contentdefaults.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/luav2/contentdefaults.hpp" @ONLY)

add_component_dir (mwscript
    catalog runtime dispatcher scheduler bindings context classselection
    )

foreach(module IN ITEMS init commands/character commands/world commands/crime commands/map functions/queries)
    set(source "${CMAKE_SOURCE_DIR}/files/data/scripts/numidium-v2/morrowind/mwscript/${module}.lua")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    get_filename_component(name "${module}" NAME)
    file(READ "${source}" mwscript_${name})
endforeach()
configure_file(mwscript/rules.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/mwscript/rules.hpp" @ONLY)

add_component_dir (l10n
    messagebundles manager
    )

add_component_dir (settings
    categories
    categories/camera
    categories/cells
    categories/fog
    categories/game
    categories/general
    categories/groundcover
    categories/gui
    categories/hud
    categories/input
    categories/lua
    categories/map
    categories/models
    categories/navigator
    categories/physics
    categories/postprocessing
    categories/saves
    categories/shaders
    categories/shadows
    categories/sound
    categories/stereo
    categories/stereoview
    categories/terrain
    categories/video
    categories/water
    categories/windows
    gyroscopeaxis
    hrtfmode
    navmeshrendermode
    parser
    sanitizer
    sanitizerimpl
    settings
    settingvalue
    shadermanager
    values
    windowmode
    )

add_component_dir (bgsm
    stream file
    )

add_component_dir (spt
    stream file readtree readprop readmap readmisc readext
    )

add_component_dir (bsa
    bsafile compressedbsafile ba2gnrlfile ba2dx10file ba2file memorystream
    )


add_component_dir (vfs
    manager archive bsaarchive filesystemarchive pathutil registerarchives
    )

add_component_dir (resource
    scenemanager keyframemanager imagemanager animblendrulesmanager collisionshape collisionshapemanager colladacollision model scenemodel scenecontrollers niffilemanager objectcache resourcesystem
    resourcemanager animation errormarker cachestats bgsmfilemanager sptfilemanager
    )

# Keep the fallback available before any VFS mounts, including server/tool builds.
set(error_marker "${CMAKE_CURRENT_SOURCE_DIR}/resource/errormarker.nif")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${error_marker}")
file(READ "${error_marker}" error_marker_hex HEX)
string(REGEX REPLACE "(..)" "0x\\1," error_marker_bytes "${error_marker_hex}")
configure_file(resource/markerbytes.hpp.in "${CMAKE_CURRENT_BINARY_DIR}/resource/markerbytes.hpp" @ONLY)

add_component_dir (asset collada)
# Keep importer headers private to the Collada reader and its consumers.
set_source_files_properties(asset/collada.cpp resource/animation.cpp resource/colladacollision.cpp resource/scenemodel.cpp sceneutil/colladascene.cpp
    PROPERTIES INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:assimp,INTERFACE_INCLUDE_DIRECTORIES>")
if(NOT TARGET pugixml::pugixml)
    FetchContent_GetProperties(numidium_assimp SOURCE_DIR assimp_source)
    set_property(SOURCE asset/collada.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${assimp_source}/contrib/pugixml/src")
endif()

add_component_dir (render scene actor actormotion image texture hierarchy rig uitexture debuggeometry lighting)

add_component_dir(sceneutil
    actorbindings placement workqueue detourdebugdraw navmesh agentpath animblendrules recastmesh
    screencapture unrefqueue lightcommon keyframe textkeymap viewportprojection packedcolor
    )

add_component_dir (nif
    renderdata
    base collisionloader havokcollision controller data effect extra niffile nifkey animation locomotion egm facegen nifstream niftypes node parent particle physics property record recordptr texture
    )

add_component_dir (toutf8
    tablesgen
    toutf8
    )

add_component_dir(esm attr common defs gameformat esmcommon records util luascripts format refid esmbridge esmterrain
    formid
    fourcc
    stringrefid
    generatedrefid
    indexrefid
    serializerefid
    esm3exteriorcellrefid
    quaternion
    vector3
    exteriorcelllocation
    )

add_component_dir(fx pass technique lexer lexertypes parseconstants widgets sampler uniforms)

add_component_dir(std140 ubo)

add_component_dir (esm3
    esmreader esmwriter loadacti loadalch loadappa loadarmo loadbody loadbook loadbsgn loadcell
    loadclas loadclot loadcont loadcrea loaddial loaddoor loadench loadfact loadglob loadgmst
    loadinfo loadingr loadland loadlevlist loadligh loadlock loadprob loadrepa loadltex loadmgef loadmisc
    loadnpc npcattributes loadpgrd loadrace loadregn loadscpt loadskil loadsndg loadsoun loadspel loadsscr loadstat
    loadweap aipackage effectlist spelllist variant variantimp loadtes3 cellref filter
    savedgame locals globalscript player objectstate cellid cellstate globalmap
    inventorystate containerstate npcstate creaturestate dialoguestate statstate npcstats creaturestats
    weatherstate quickkeys fogstate spellstate activespells creaturelevliststate doorstate projectilestate debugprofile
    aisequence magiceffects custommarkerstate stolenitems transport animationstate controlsstate mappings readerscache
    infoorder timestamp formatversion landrecorddata selectiongroup dialoguecondition
    refnum actoridconverter
    )

add_component_dir (esmterrain
    gridsampling
    storage
    )

add_component_dir (esm4
    actor
    model
    cellgrid
    common
    dialogue
    effect
    grid
    grouptype
    inventory
    lighting
    loadachr
    loadacti
    loadalch
    loadaloc
    loadammo
    loadanio
    loadappa
    loadarma
    loadarmo
    loadaspc
    loadbook
    loadbptd
    loadcell
    loadclas
    loadclfm
    loadclot
    loadcont
    loadcrea
    loaddial
    loaddobj
    loaddoor
    loadeyes
    loadflor
    loadflst
    loadfurn
    loadglob
    loadgmst
    loadgras
    loadgrup
    loadhair
    loadhdpt
    loadidle
    loadidlm
    loadimod
    loadinfo
    loadingr
    loadkeym
    loadland
    loadlgtm
    loadligh
    loadltex
    loadlvlc
    loadlvli
    loadlvln
    loadmato
    loadmisc
    loadmset
    loadmstt
    loadmusc
    loadnavi
    loadnavm
    loadnote
    loadnpc
    loadotft
    loadpack
    loadpgrd
    loadpgre
    loadpwat
    loadqust
    loadrace
    loadrefr
    loadregn
    loadroad
    loadsbsp
    loadscol
    loadscpt
    loadscrl
    loadsgst
    loadslgm
    loadsndr
    loadsoun
    loadstat
    loadtact
    loadterm
    loadtes4
    loadtree
    loadtxst
    loadweap
    loadwrld
    magiceffectid
    reader
    readerutils
    reference
    script
    typetraits
    vertex
)

add_component_dir (misc
    barrier boundingsphere budgetmeasurement color compression constants convert coordinateconverter display endianness float16 frameratelimiter framestats framehistory performance streamingprofile
    guarded math mathutil vector bounds rotation messageformatparser notnullptr objectpool progressreporter resourcehelpers
    rng strongtypedef thread timeconvert timer tuplehelpers tuplemeta utf8stream weakcache windows
    )

add_component_dir (misc/strings
    algorithm conversion format lower
    )

add_component_dir (debug
    debugging debuglog writeflags
    )
add_component_dir (files
    linuxpath androidpath windowspath macospath fixedpath multidircollection collections configurationmanager
    constrainedfilestream memorystream hash configfileparser openfile constrainedfilestreambuf conversion
    istreamptr streamwithbuffer utils binarystream
    )

if(NOT CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
    set_source_files_properties(files/configfileparser.cpp PROPERTIES COMPILE_FLAGS -Wno-shadow)
endif()

if (NOT WIN32 AND NOT APPLE)
    set_source_files_properties(files/linuxpath.cpp PROPERTIES COMPILE_DEFINITIONS "GLOBAL_DATA_PATH=\"${GLOBAL_DATA_PATH}\";GLOBAL_CONFIG_PATH=\"${GLOBAL_CONFIG_PATH}\"")
endif ()

add_component_dir (compiler
    context controlparser errorhandler exception exprparser extensions fileparser generator
    lineparser literals locals output parser scanner scriptparser skipparser streamerrorhandler
    stringparser tokenloc nullerrorhandler opcodes extensions0 declarationparser
    quickfileparser discardparser junkparser
    )

add_component_dir (interpreter
    context controlopcodes genericopcodes installopcodes interpreter localopcodes mathopcodes
    miscopcodes opcodes program runtime types defines
    )

add_component_dir (translation
    translation
    )

add_component_dir(terrain storage world defs quadtreeworld quadtreenode viewdata view pagesource topology
    )

add_component_dir (loadinglistener
    loadinglistener asynclistener
    )

add_component_dir (myguiplatform
    myguirendermanager myguidatamanager myguiplatform myguitexture myguiloglistener additivelayer scalinglayer
    )

add_component_dir (widgets
    box fontwrapper imagebutton tags list numericeditbox sharedstatebutton windowcaption widgets
    )

add_component_dir (fontloader
    fontloader
    )

add_component_dir (sdlutil
    display
    events
    imagetosurface
    sdlcursormanager
    sdlinputwrapper
    reservedkeys sdlmappings
    sdlvideowrapper
    vsyncmode
    )

add_component_dir (version
    version
    )

add_component_dir (fallback
    fallback validate
    )

add_component_dir (lua_ui
    registerscriptsettings scriptsettings
    properties widget input element util layers content alignment resources
    adapter text textedit window image container flex padding
    )
copy_resource_file("lua_ui/content.lua" "${NUMIDIUM_RESOURCES_ROOT}" "resources/lua_libs/content.lua")


if(WIN32)
    add_component_dir (crashcatcher
        windowscrashcatcher
        windowscrashdumppathhelpers
        windowscrashmonitor
        windowscrashshm
    )
elseif(NOT ANDROID)
    add_component_dir (crashcatcher
        crashcatcher
    )
    if (EXTRA_DEBUGINFOD_URLS)
        set_source_files_properties(crashcatcher/crashcatcher.cpp PROPERTIES COMPILE_DEFINITIONS "EXTRA_DEBUGINFOD_URLS=\"${EXTRA_DEBUGINFOD_URLS}\"")
    endif ()
endif()

add_component_dir(detournavigator
    agentbounds
    areatype
    asyncnavmeshupdater
    bounds
    cellgridbounds
    changetype
    collisionshapetype
    commulativeaabb
    dbrefgeometryobject
    debug
    exceptions
    findrandompointaroundcircle
    findsmoothpath
    flags
    generatenavmeshtile
    gettilespositions
    guardednavmeshcacheitem
    heightfieldshape
    makenavmesh
    navigator
    navigatorimpl
    navigatorstub
    navigatorutils
    navmeshcacheitem
    navmeshdata
    navmeshdb
    navmeshdbutils
    navmeshmanager
    navmeshtilescache
    navmeshtileview
    objectid
    objecttransform
    offmeshconnection
    offmeshconnectionsmanager
    preparednavmeshdata
    preparednavmeshdatatuple
    raycast
    recast
    recastallocutils
    recastcontext
    recastglobalallocator
    recastmesh
    recastmeshbuilder
    recastmeshobject
    recastmeshprovider
    recastmeshtiles
    recastparams
    recasttempallocator
    ref
    serialization
    settings
    settingsutils
    sharednavmeshcacheitem
    stats
    status
    tilebounds
    tilecachedrecastmeshmanager
    tileposition
    tilespositionsrange
    updateguard
    version
    waitconditiontype
    )

add_component_dir(loadinglistener
    reporter
    )

add_component_dir(serialization
    binaryreader
    binarywriter
    vectoryaml
    sizeaccumulator
    )

add_component_dir(persistence
    database
    query
    serialization
    store
)

add_component_dir(sqlite3
    db
    error
    request
    statement
    transaction
)

add_component_dir(esmloader
    tes4index tes4cell staticinterior
    worldcontent cellindex cellloader markers actorrecords actorbounds cellcollision inventory recordloader
    lessbyid
    load
    esmdata
)

add_component_dir(navmeshtool
    protocol
    )

add_component_dir(platform
    platform
    file
    )

if (WIN32)
    add_component_dir(platform
        filewin32
        )
elseif (UNIX)
    add_component_dir(platform
        fileposix
        )
else ()
    add_component_dir(platform
        filestdio
        )
endif()

add_component_dir(testing
    expecterror
    util
)

if (USE_QT)
    add_component_qt_dir (contentselector
        model/modelitem model/esmfile
        model/contentmodel
        model/loadordererror
        view/combobox view/contentselector
        )

    add_component_qt_dir (config
        gamesettings
        launchersettings
        )

    add_component_qt_dir (l10n
        qttranslations
        )

    add_component_qt_dir (process
        processinvoker
        )

    add_component_qt_dir (misc
        helpviewer utf8qtextstream hash scalableicon
        )

    add_component_qt_dir (files
        qtconversion
        qtconfigpath
        )

    add_component_qt_dir (platform
        application
        )

    add_component_qt_dir (vfs
        qtconversion
        )

endif()

if (MSVC)
    # these TUs take a lot of memory for codegen
    # in CI, they often go over the 8GB memory limit if another cl.exe is running at the same time
    # this option (make sure you're not looking at the docs for the identically-named linker option) stops four codegen threads being spun off
    # it hurts build time ~33% to enable this unnecessarily, though, so target it to the hungriest boys
    set_source_files_properties(
        detournavigator/tilecachedrecastmeshmanager.cpp
        lua/utilpackage.cpp
        PROPERTIES
        COMPILE_OPTIONS /cgthreads1
    )
endif()

include_directories(${CMAKE_CURRENT_BINARY_DIR})

if (NUMIDIUM_USE_SYSTEM_SQLITE3)
    find_package(SQLite3 REQUIRED)
    if(NOT TARGET SQLite3::SQLite3) # CMake < 4.3
        add_library(SQLite3::SQLite3 ALIAS SQLite::SQLite3)
    endif()
endif()

find_package(PNG REQUIRED)
find_package(libjpeg-turbo CONFIG QUIET)
if(NOT TARGET libjpeg-turbo::turbojpeg)
    find_path(TURBOJPEG_INCLUDE_DIR turbojpeg.h REQUIRED)
    find_library(TURBOJPEG_LIBRARY NAMES turbojpeg REQUIRED)
    add_library(libjpeg-turbo::turbojpeg UNKNOWN IMPORTED)
    set_target_properties(libjpeg-turbo::turbojpeg PROPERTIES
        IMPORTED_LOCATION "${TURBOJPEG_LIBRARY}"
        INTERFACE_INCLUDE_DIRECTORIES "${TURBOJPEG_INCLUDE_DIR}")
endif()

add_library(components STATIC ${COMPONENT_FILES})
if(TARGET numidium-sdl-runtime)
    add_dependencies(components numidium-sdl-runtime)
endif()

if (ANDROID)
    set_property(TARGET components PROPERTY POSITION_INDEPENDENT_CODE ON)
endif()

if (APPLE)
    target_compile_definitions(components PUBLIC GL_SILENCE_DEPRECATION=1)
endif()

target_link_libraries(components
    "$<LINK_ONLY:assimp::assimp>"
    # ensure flags like -pthreads are set if necessary
    Threads::Threads
    PNG::PNG
    libjpeg-turbo::turbojpeg

    Boost::program_options
    Boost::iostreams

    SDL3::SDL3
    ${MyGUI_LIBRARIES}
    Luau.VM
    Luau.Compiler
    LZ4::LZ4
    RecastNavigation::DebugUtils
    RecastNavigation::Detour
    RecastNavigation::Recast

    Base64
    SQLite3::SQLite3
    smhasher
    glm::glm
    ${ICU_LIBRARIES}
    ZLIB::ZLIB
    )

if(yaml-cpp_VERSION VERSION_GREATER_EQUAL 0.8.0)
    target_link_libraries(components yaml-cpp::yaml-cpp)
else()
    target_link_libraries(components yaml-cpp)
endif()


if (USE_QT)
    add_library(components_qt STATIC ${COMPONENT_QT_FILES})
    target_link_libraries(components_qt components Qt::Widgets Qt::Core)

    if (BUILD_LAUNCHER OR BUILD_WIZARD)
        add_dependencies(components_qt qm-files)
    endif()

    if (BUILD_WITH_CODE_COVERAGE)
        target_compile_options(components_qt PRIVATE --coverage)
        target_link_libraries(components_qt gcov)
    endif()
endif()

# Only the editor and its graph fixtures use the legacy renderer.
if(NUMIDIUM_EDITOR_GRAPH)
    add_library(numidium-editor-graphics STATIC)
    # Keep editor assets out of the runtime archive, including in unity builds.
    function(add_editor_sources dir)
        set(COMPONENT_FILES)
        set(NUMIDIUM_UNITY_BUILD OFF)
        add_component_dir(${dir} ${ARGN})
        target_sources(numidium-editor-graphics PRIVATE ${COMPONENT_FILES})
    endfunction()

    add_editor_sources(resource editorscenemanager)
    add_editor_sources(misc osguservalues)
    add_editor_sources(sceneutil
        textureimage colladascene renderdata clone attach visitor util statesetupdater stateupdater controller skeleton
        riggeometry morphgeometry lightcontroller lightmanager lightutil positionattitudetransform pathgridutil
        waterutil optimizer depth color riggeometryosgaextension extradata cullsafeboundsvisitor nodecallback
        templateref userdata glextensions fog texmat material billboardgeometry editorconvert
    )
    add_editor_sources(terrain buffercache terraingrid material terraindrawable texturemanager chunkmanager cellborder)
    add_editor_sources(shader shadermanager shadervisitor removedalphafunc)
    add_editor_sources(nifosg autotransform nifloader controller particle matrixtransform)
    add_editor_sources(sptosg sptloader)
    target_include_directories(numidium-editor-graphics SYSTEM BEFORE PUBLIC ${OPENSCENEGRAPH_INCLUDE_DIRS})
    if(OSG_STATIC)
        target_compile_definitions(numidium-editor-graphics PUBLIC OSG_LIBRARY_STATIC)
    endif()

    target_link_libraries(numidium-editor-graphics PUBLIC
        components
        # CMake's built-in OSG finder does not use pkgconfig, so we have to
        # manually ensure the order is correct for inter-library dependencies.
        # This only makes a difference with `-DNUMIDIUM_USE_SYSTEM_OSG=ON -DOSG_STATIC=ON`.
        # https://gitlab.kitware.com/cmake/cmake/-/issues/21701
        ${OSGPARTICLE_LIBRARIES}
        ${OSGANIMATION_LIBRARIES}
        ${OSGTEXT_LIBRARIES}
        ${OSGUTIL_LIBRARIES}
        ${OSGSIM_LIBRARIES}
        ${OSG_LIBRARIES}
        ${OPENTHREADS_LIBRARIES}
    )
    if (OSG_STATIC AND CMAKE_SYSTEM_NAME MATCHES "Linux")
        find_package(X11 REQUIRED COMPONENTS Xinerama Xrandr)
        target_link_libraries(numidium-editor-graphics PUBLIC ${CMAKE_DL_LIBS} X11::X11 X11::Xinerama X11::Xrandr)
        find_package(Fontconfig MODULE)
        if(Fontconfig_FOUND)
            target_link_libraries(numidium-editor-graphics PUBLIC Fontconfig::Fontconfig)
        endif()
    endif()
endif()

if (WIN32)
    target_link_libraries(components shlwapi)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(components PRIVATE --coverage)
    target_link_libraries(components gcov)
endif()


# Make the variable accessible for other subdirectories
set(COMPONENT_FILES ${COMPONENT_FILES} PARENT_SCOPE)

target_compile_definitions(components PUBLIC
    $<$<NOT:$<BOOL:${NUMIDIUM_USE_SYSTEM_MYGUI}>>:MYGUI_DONT_USE_OBSOLETE=ON>
)

if(USE_QT)
    set_property(TARGET components_qt PROPERTY AUTOMOC ON)
    set_property(TARGET components_qt PROPERTY AUTOUIC ON)
    set_property(TARGET components_qt PROPERTY AUTOUIC_SEARCH_PATHS contentselector)
endif(USE_QT)

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    if(NUMIDIUM_EDITOR_GRAPH)
        target_precompile_headers(numidium-editor-graphics PRIVATE <osg/State> <osg/StateSet> <osg/Node> <osg/Drawable> <osg/Camera>)
    endif()
    target_precompile_headers(components PRIVATE

        <MyGUI_Widget.h>

        <algorithm>
        <filesystem>
        <fstream>
        <functional>
        <memory>
        <ostream>
        <string>
        <vector>
    )

    target_precompile_headers(components PRIVATE

        <boost/program_options/options_description.hpp>
    )
endif()
