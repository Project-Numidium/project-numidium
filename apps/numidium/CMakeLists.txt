set(NUMIDIUM_SOURCES
    engine.cpp
    options.cpp
)

set(NUMIDIUM_RESOURCES
    ${CMAKE_SOURCE_DIR}/files/windows/numidium.rc
    ${CMAKE_SOURCE_DIR}/files/windows/numidium.exe.manifest
)

set(NUMIDIUM_HEADERS
    mwrender/worldpresenter.hpp
    doc.hpp
    engine.hpp
    options.hpp
    profile.hpp
)

source_group(apps/numidium FILES main.cpp androidmain.cpp ${NUMIDIUM_SOURCES} ${NUMIDIUM_HEADERS} ${NUMIDIUM_RESOURCES})

add_numidium_dir (mwrender
    actors objects renderingmanager worldscene interiorscene replicaactorrenderer
    actorrig actoranimator actorappearance facegenappearance animation rotatecontroller sky skyutil npcanimation esm4npcanimation vismask
    creatureanimation effectmanager renderinginterface pathgrid rendermode weaponanimation screenshotmanager
    atlas maprenderer globalmap characterpreview camera localmap water terrainstorage ripplesimulation
    renderbin actoranimation landmanager navmesh actorspaths recastmesh fogmanager objectpaging groundcover
    postprocessor
    actorutil animationpriority bonegroup blendmask animblendcontroller texturereport
    )

add_numidium_dir (mwinput
    actions actionmanager bindingsmanager controllermanager controlswitch
    inputmanagerimp mousemanager keyboardmanager sensormanager gyromanager
    )

add_numidium_dir (mwgui
    layout textinput widgets race class birth review windowmanagerimp dialogue
    windowbase statswindow messagebox charactercreation
    windowpinnablebase tooltips scrollwindow bookwindow resourceskin
    formatting inventorywindow container hud countdialog tradewindow
    confirmationdialog alchemywindow referenceinterface spellwindow quickkeysmenu
    itemselection spellbuyingwindow loadingscreen levelupdialog spellcreationdialog
    enchantingdialog trainingwindow travelwindow exposedwindow cursor spellicons
    merchantrepair repair soulgemdialog companionwindow bookpage
    itemmodel containeritemmodel inventoryitemmodel sortfilteritemmodel itemview
    tradeitemmodel companionitemmodel pickpocketitemmodel controllers
    recharge mode videowidget backgroundimage itemwidget screenfader debugwindow spellmodel spellview
    draganddrop timeadvancer jailscreen itemchargeview keyboardnavigation textcolours statswatcher
    postprocessorhud settings worlditemmodel itemtransfer controllerbuttonsoverlay inventorytabsoverlay
    )

add_numidium_dir (mwdialogue
    dialoguemanagerimp filter selectwrapper keywordsearch scripttest
    )

add_numidium_dir (mwscript
    locals scriptmanagerimp compilercontext interpretercontext cellextensions miscextensions
    guiextensions soundextensions skyextensions statsextensions containerextensions
    aiextensions controlextensions extensions globalscripts ref dialogueextensions
    animationextensions transformationextensions consoleextensions userextensions
    )

add_numidium_dir (mwlua
    objectcache luamanagerimp object objectlists userdataserializer luaevents engineevents objectvariant loadscripts contentbindings
    context menuscripts globalscripts localscripts playerscripts luabindings objectbindings cellbindings coremwscriptbindings
    mwscriptbindings camerabindings uibindings soundbindings inputbindings nearbybindings dialoguebindings
    postprocessingbindings stats recordstore debugbindings corebindings worldbindings worker landbindings magicbindings factionbindings
    classbindings itemdata inputprocessor animationbindings birthsignbindings racebindings markupbindings weatherbindings regionbindings
    types/types types/door types/item types/actor types/container types/lockable types/weapon types/npc types/bodypart
    types/creature types/player types/activator types/book types/lockpick types/probe types/apparatus
    types/potion types/ingredient types/misc types/repair types/armor types/light types/static
    types/clothing types/levelledlist types/terminal magictypebindings
    )

add_numidium_dir (mwsound
    soundmanagerimp openaloutput ffmpegdecoder headcache warmqueue sound soundbuffer sounddecoder soundoutput
    loudness movieaudiofactory alext efx efxpresets regionsoundselector watersoundupdater
    )

add_numidium_dir (mwworld
    refdata worldimp scene globals class action nullaction actionteleport
    containerstore actiontalk actiontake manualref player cellvisitors failedaction
    worldmodel localscripts customdata inventorystore ptr actionopen actionread actionharvest
    actionequip timestamp actionalchemy cellstore actionapply actioneat
    store esmstore fallback actionrepair actionsoulgem livecellref actiondoor
    contentloader esmloader actiontrap cellreflist cellref weather projectilemanager
    cellpreloader datetimemanager groundcoverstore magiceffects cell ptrregistry
    positioncellgrid
    )

add_numidium_dir (mwphysics
    physicssystem collisiontype actor object heightfield movementsolver projectile raycasting mtphysics
    )
add_numidium_dir (mwrender collisiondebugdraw)
add_numidium_dir (mwphysics queryprofile)

add_numidium_dir (mwclass
    classes activator creature npc weapon armor potion apparatus book clothing container door
    ingredient creaturelevlist itemlevlist light lockpick misc probe repair static actor bodypart
    esm4base esm4npc door4 light4
    )

add_numidium_dir (mwmechanics
    mechanicsmanagerimp stat creaturestats magiceffects movement movingtarget actorutil spelllist
    drawstate spells activespells npcstats aipackage aisequence aipursue alchemy aiwander aitravel aifollow aiavoiddoor aibreathe
    aicast aiescort aiface aiactivate aicombat recharge repair enchanting pathfinding security spellcasting spellresistance
    disease pickpocket levelledlist combat steering obstacle autocalcspell difficultyscaling aicombataction summoning
    character actors objects aistate weaponpriority spellpriority weapontype spellutil
    spelleffects
    )

add_numidium_dir (mwstate
    statemanagerimp
    )

add_numidium_dir (mwbase
    environment world scriptmanager dialoguemanager soundmanager mechanicsmanager
    inputmanager windowmanager statemanager luamanager
    )

# Main executable

add_numidium_dir (mwluav2
    actorpresentation bindings bindingcontext client contentpreparation inventoryadapter networkview replicaworldview
    )

add_numidium_dir (mwluav2/classes/services
    cameraservice contentservice cursorservice displayservice fontservice inputactionservice interactionviewservice inventoryviewservice mapservice performanceservice playercontrolservice l10nservice loadingservice menuservice networkservice
    characterreview morrowindcharacterservice renderservice rendertextureservice runservice saveservice scriptsettingsservice settingsservice settingsstore soundservice
    uiservice userinput userinputservice vfsservice windowlayouts
    )

add_numidium_dir (mwluav2/classes
    animator
    camera viewport scenenode ui uibindings widget layoutbindings
    )

add_numidium_dir (mwluav2/datatypes
    colors imageresource layoutvalues signal
    )

add_numidium_dir (mwluav2/enums
    enums inputdevice layoutenums
    )

add_numidium_dir (mwluav2/layoutengine
    layout geometry layoutnode myguirenderer
    )

add_library(numidium-lib STATIC
    ${NUMIDIUM_FILES}
    ${NUMIDIUM_SOURCES}
)

# Only the client needs a runtime GLSL compiler. The server and editor do not load NFX.
find_package(glslang CONFIG REQUIRED HINTS "$ENV{VULKAN_SDK}" "${CMAKE_SOURCE_DIR}/deps/vulkan-vcpkg/installed/x64-windows")
add_library(numidium-nfx STATIC mwrender/nfx.cpp mwrender/nfx.hpp)
target_link_libraries(numidium-nfx PRIVATE components glslang::SPIRV glslang::glslang glslang::glslang-default-resource-limits)
target_link_libraries(numidium-lib numidium-network numidium-nfx)

if (BUILD_TESTING AND NOT ANDROID)
    numidium_add_executable(numidium-physics-worker ../numidium_server/physicsparity/worker.cpp)
    target_link_libraries(numidium-physics-worker PRIVATE numidium-lib)
    add_test(NAME numidium-physics-worker COMMAND numidium-physics-worker --worker-solver)
    add_test(NAME numidium-physics-crossing COMMAND numidium-physics-worker --crossing)
    add_test(NAME numidium-physics-extra-motion COMMAND numidium-physics-worker --extra-motion)
endif()
target_sources(numidium-lib PRIVATE mwluav2/classes/services/worldsaves.cpp mwluav2/classes/services/worldsaves.hpp
    mwluav2/classes/services/scenemodel.cpp mwluav2/classes/services/shaderservice.cpp)

if (MSVC)
    # these TUs take a lot of memory for codegen
    # in CI, they often go over the 8GB memory limit if another cl.exe is running at the same time
    # this option (make sure you're not looking at the docs for the identically-named linker option) stops four codegen threads being spun off
    # it hurts build time ~33% to enable this unnecessarily, though, so target it to the hungriest boys
    set_source_files_properties(
        mwlua/dialoguebindings.cpp
        mwlua/magicbindings.cpp
        mwlua/objectbindings
        mwlua/stats.cpp
        mwworld/esmstore.cpp
        PROPERTIES
        COMPILE_OPTIONS /cgthreads1
    )
endif()

if(BUILD_NUMIDIUM)
    if (ANDROID)
        add_library(numidium SHARED
            main.cpp
            androidmain.cpp
        )
    else()
        numidium_add_executable(numidium
            ${APPLE_BUNDLE_RESOURCES}
            ${NUMIDIUM_RESOURCES}
            main.cpp
        )
    endif()

    target_link_libraries(numidium numidium-lib)
    target_sources(numidium PRIVATE
        mwrender/vsgwindow.cpp mwrender/vsgwindow.hpp
        mwrender/vsgdiagnostics.cpp mwrender/vsgdiagnostics.hpp
        mwrender/vsgframe.cpp mwrender/vsgframe.hpp
        mwrender/vsgvisibility.cpp mwrender/vsgvisibility.hpp mwrender/vsgviews.hpp
        mwrender/vsgscene.cpp mwrender/vsgscene.hpp mwrender/vsglighting.hpp
        mwrender/vsgtextures.cpp mwrender/vsgtextures.hpp
        mwrender/vsgbounce.cpp mwrender/vsgbounce.hpp
        mwrender/vsgmorph.cpp mwrender/vsgmorph.hpp
        mwrender/vsgmodels.cpp mwrender/vsgmodels.hpp
        mwrender/vsgeffects.cpp mwrender/vsgeffects.hpp
        mwrender/vsgexterior.cpp mwrender/vsgexterior.hpp
        mwrender/vsgactors.cpp mwrender/vsgactors.hpp
        mwrender/vsgpages.cpp mwrender/vsgpages.hpp
        mwrender/vsgpreviews.cpp mwrender/vsgpreviews.hpp
        mwrender/vsgui.cpp mwrender/vsgui.hpp)
    set(environment_shaders
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/indirect.glsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/materials.glsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/vegetation.glsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/environment.glsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/scattering.glsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/lighting.glsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/frame.glsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/volumes.glsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/lightvolumes.glsl"
        "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/rain.glsl"
        "${CMAKE_SOURCE_DIR}/files/shaders/lib/water/fresnel.glsl")
    foreach(shader particle.vert particle.frag clouds.frag composite.vert composite.frag visibility.comp bounce.comp morph.comp terrain.vert terrain.frag atmosphere.vert atmosphere.frag actor.vert interior.vert interior.frag ui.vert ui.frag collision.vert collision.frag)
        string(REPLACE "." "_" symbol "${shader}")
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/${shader}")
        set(output "${CMAKE_CURRENT_BINARY_DIR}/${shader}.hpp")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${NUMIDIUM_GLSLANG}" -V --vn "${symbol}" -o "${output}" "${source}"
            DEPENDS "${source}" ${environment_shaders} "${NUMIDIUM_GLSLANG}" VERBATIM)
        target_sources(numidium PRIVATE "${output}")
    endforeach()
    foreach(surface interior terrain)
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/${surface}.frag")
        set(output "${CMAKE_CURRENT_BINARY_DIR}/map_${surface}.frag.hpp")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${NUMIDIUM_GLSLANG}" -V -DLOCAL_MAP=1 --vn "map_${surface}" -o "${output}" "${source}"
            DEPENDS "${source}" ${environment_shaders} "${NUMIDIUM_GLSLANG}" VERBATIM)
        target_sources(numidium PRIVATE "${output}")
    endforeach()
    foreach(variant actor.vert visibility.comp)
        string(REPLACE "." "_" symbol "${variant}")
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/${variant}")
        set(output "${CMAKE_CURRENT_BINARY_DIR}/paged_${variant}.hpp")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${NUMIDIUM_GLSLANG}" -V -DPAGED=1 --vn "paged_${symbol}" -o "${output}" "${source}"
            DEPENDS "${source}" ${environment_shaders} "${NUMIDIUM_GLSLANG}" VERBATIM)
        target_sources(numidium PRIVATE "${output}")
    endforeach()
    function(numidium_indexed_shader name shader)
        set(source "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/${shader}")
        set(output "${CMAKE_CURRENT_BINARY_DIR}/${name}.hpp")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${NUMIDIUM_GLSLANG}" -V -DINDEXED=1 ${ARGN} --vn "${name}" -o "${output}" "${source}"
            DEPENDS "${source}" ${environment_shaders} "${NUMIDIUM_GLSLANG}" VERBATIM)
        target_sources(numidium PRIVATE "${output}")
    endfunction()
    numidium_indexed_shader(indexed_actor actor.vert -DPAGED=1)
    numidium_indexed_shader(indexed_interior interior.frag)
    numidium_indexed_shader(indexed_shadow interior.frag -DDEPTH_ONLY=1)
    numidium_indexed_shader(indexed_map interior.frag -DLOCAL_MAP=1)
    set(indirect_vertex "${CMAKE_CURRENT_BINARY_DIR}/indirect.vert.hpp")
    set(vertex_source "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/interior.vert")
    add_custom_command(OUTPUT "${indirect_vertex}"
        COMMAND "${NUMIDIUM_GLSLANG}" -V -DINDIRECT=1 --vn indirect_vert -o "${indirect_vertex}" "${vertex_source}"
        DEPENDS "${vertex_source}" ${environment_shaders} "${NUMIDIUM_GLSLANG}" VERBATIM)
    set(shadow_fragment "${CMAKE_CURRENT_BINARY_DIR}/shadow.frag.hpp")
    set(fragment_source "${CMAKE_CURRENT_SOURCE_DIR}/mwrender/shaders/interior.frag")
    add_custom_command(OUTPUT "${shadow_fragment}"
        COMMAND "${NUMIDIUM_GLSLANG}" -V -DDEPTH_ONLY=1 --vn shadow_frag -o "${shadow_fragment}" "${fragment_source}"
        DEPENDS "${fragment_source}" ${environment_shaders} "${NUMIDIUM_GLSLANG}" VERBATIM)
    target_sources(numidium PRIVATE "${indirect_vertex}" "${shadow_fragment}")
    target_include_directories(numidium PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
    target_link_libraries(numidium vsg::vsg)
    if(MSVC)
        # SDL checks for a working system loader before the first Vulkan call.
        target_link_options(numidium PRIVATE /DELAYLOAD:vulkan-1.dll)
        target_link_libraries(numidium delayimp)
    endif()
endif()

# Sound stuff - here so CMake doesn't stupidly recompile EVERYTHING
# when we change the backend.
include_directories(
    ${FFmpeg_INCLUDE_DIRS}
)

target_link_libraries(numidium-lib
    Boost::program_options
    OpenAL::OpenAL
    ${FFmpeg_LIBRARIES}
    ${MyGUI_LIBRARIES}
    SDL3::SDL3
    ${RecastNavigation_LIBRARIES}
    ffmpeg-videoplayer
    oics
    components
)

if (MSVC AND PRECOMPILE_HEADERS_WITH_MSVC)
    target_precompile_headers(numidium-lib PRIVATE
        <boost/program_options/options_description.hpp>

        <glm/gtc/quaternion.hpp>

        <MyGUI_Widget.h>

        <algorithm>
        <filesystem>
        <fstream>
        <functional>
        <memory>
        <string>
        <string_view>
        <vector>
    )
endif()

if (ANDROID)
    target_link_libraries(numidium-lib EGL android log z)
endif (ANDROID)

if (USE_SYSTEM_TINYXML)
    target_link_libraries(numidium-lib ${TinyXML_LIBRARIES})
endif()

if(APPLE AND BUILD_NUMIDIUM)
    set(BUNDLE_RESOURCES_DIR "${APP_BUNDLE_DIR}/Contents/Resources")

    set(NUMIDIUM_RESOURCES_ROOT ${BUNDLE_RESOURCES_DIR})

    add_subdirectory(../../files/ ${CMAKE_CURRENT_BINARY_DIR}/files)

    configure_file("${Numidium_BINARY_DIR}/defaults.bin" ${BUNDLE_RESOURCES_DIR} COPYONLY)
    configure_file("${Numidium_BINARY_DIR}/numidium.cfg" ${BUNDLE_RESOURCES_DIR} COPYONLY)
    configure_file("${Numidium_BINARY_DIR}/gamecontrollerdb.txt" ${BUNDLE_RESOURCES_DIR} COPYONLY)

    add_custom_command(TARGET numidium
        POST_BUILD
        COMMAND cp "${Numidium_BINARY_DIR}/resources/version" "${BUNDLE_RESOURCES_DIR}/resources")

    find_library(COCOA_FRAMEWORK Cocoa)
    find_library(IOKIT_FRAMEWORK IOKit)
    target_link_libraries(numidium ${COCOA_FRAMEWORK} ${IOKIT_FRAMEWORK})

    if (FFmpeg_FOUND)
        target_link_options(numidium PRIVATE "LINKER:SHELL:-framework CoreVideo"
                                           "LINKER:SHELL:-framework CoreMedia"
                                           "LINKER:SHELL:-framework VideoToolbox"
                                           "LINKER:SHELL:-framework AudioToolbox"
                                           "LINKER:SHELL:-framework VideoDecodeAcceleration")
    endif()
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium-lib PRIVATE --coverage)
    target_link_libraries(numidium-lib gcov)
    if (NOT ANDROID AND BUILD_NUMIDIUM)
        target_compile_options(numidium PRIVATE --coverage)
        target_link_libraries(numidium gcov)
    endif()
endif()

if (NOT APPLE AND BUILD_NUMIDIUM)
    install(TARGETS numidium RUNTIME_DEPENDENCY_SET numidium-dependencies)
endif()

if(BUILD_TESTING AND NOT ANDROID)
    if(TARGET numidium AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        add_test(NAME numidium-client-graphics-imports
            COMMAND "${CMAKE_COMMAND}" "-DLINKER=${CMAKE_LINKER}" "-DCLIENT=$<TARGET_FILE:numidium>"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/../numidium_tests/checkclientimports.cmake")
    endif()

    numidium_add_executable(numidium-animation-test ../numidium_tests/mwrender/testanimationpose.cpp)
    target_link_libraries(numidium-animation-test PRIVATE numidium-lib)
    add_test(NAME numidium-animation-pose COMMAND numidium-animation-test)

    numidium_add_executable(numidium-voice-test ../numidium_tests/mwluav2/testvoice.cpp)
    target_link_libraries(numidium-voice-test PRIVATE numidium-lib)
    add_test(NAME numidium-voice-lifetime COMMAND numidium-voice-test)

    numidium_add_executable(numidium-input-test
        ../numidium_tests/mwluav2/testinput.cpp
        mwluav2/classes/services/userinput.cpp
    )
    target_include_directories(numidium-input-test PRIVATE "${CMAKE_SOURCE_DIR}")
    target_link_libraries(numidium-input-test PRIVATE SDL3::SDL3)
    if(TARGET numidium-sdl-runtime)
        add_dependencies(numidium-input-test numidium-sdl-runtime)
    endif()
    add_test(NAME numidium-sdl-input COMMAND numidium-input-test)
    set_tests_properties(numidium-sdl-input PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=dummy" TIMEOUT 20)
endif()
