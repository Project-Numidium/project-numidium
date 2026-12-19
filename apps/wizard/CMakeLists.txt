set(WIZARD
    componentselectionpage.cpp
    conclusionpage.cpp
    existinginstallationpage.cpp
    importpage.cpp
    installationtargetpage.cpp
    intropage.cpp
    languageselectionpage.cpp
    main.cpp
    mainwizard.cpp
    methodselectionpage.cpp
)

if(WIN32)
    list(APPEND WIZARD ${CMAKE_SOURCE_DIR}/files/windows/numidium-wizard.rc)
endif()

set(WIZARD_HEADER
    componentselectionpage.hpp
    conclusionpage.hpp
    existinginstallationpage.hpp
    importpage.hpp
    installationtargetpage.hpp
    intropage.hpp
    languageselectionpage.hpp
    mainwizard.hpp
    methodselectionpage.hpp
)

if (NUMIDIUM_USE_UNSHIELD)
    set (WIZARD
         ${WIZARD}
         installationpage.cpp
         unshield/inisettings.cpp
         unshield/unshieldworker.cpp
    )
    set (WIZARD_HEADER
         ${WIZARD_HEADER}
         installationpage.hpp
         unshield/inisettings.hpp
         unshield/unshieldworker.hpp
    )
    add_compile_definitions(NUMIDIUM_USE_UNSHIELD)
endif (NUMIDIUM_USE_UNSHIELD)


source_group(wizard FILES ${WIZARD} ${WIZARD_HEADER})

set(QT_USE_QTGUI 1)

set (WIZARD_RES ${CMAKE_SOURCE_DIR}/files/wizard/wizard.qrc)

# Set some platform specific settings
if(WIN32)
    set(WIZARD_RES ${WIZARD_RES} ${CMAKE_SOURCE_DIR}/files/windows/QWindowsVistaDark/dark.qrc)
    set(GUI_TYPE WIN32)
    set(QT_USE_QTMAIN TRUE)
endif(WIN32)

QT_ADD_RESOURCES(RCC_SRCS ${WIZARD_RES})

if (NUMIDIUM_USE_UNSHIELD)
    include_directories(${LIBUNSHIELD_INCLUDE_DIRS})
endif()

numidium_add_qt_executable(numidium-wizard
    ${GUI_TYPE}
    ${WIZARD}
    ${WIZARD_HEADER}
    ${RCC_SRCS}
)

add_dependencies(numidium-wizard qm-files)

target_link_libraries(numidium-wizard PRIVATE
    components_qt
)

target_link_libraries(numidium-wizard PRIVATE Qt::Widgets Qt::Core Qt::Svg)

if (NUMIDIUM_USE_UNSHIELD)
    target_link_libraries(numidium-wizard PRIVATE ${LIBUNSHIELD_LIBRARIES})
endif()

if (WIN32)
    target_sources(numidium-wizard PRIVATE ${CMAKE_SOURCE_DIR}/files/windows/other-apps.manifest)
endif()

if (BUILD_WITH_CODE_COVERAGE)
    target_compile_options(numidium-wizard PRIVATE --coverage)
    target_link_libraries(numidium-wizard PRIVATE gcov)
endif()

if (NOT APPLE)
    install(TARGETS numidium-wizard RUNTIME_DEPENDENCY_SET numidium-dependencies)

    generate_deploy_script_for_qt_app(numidium-wizard)
endif()

if(USE_QT)
    set_property(TARGET numidium-wizard PROPERTY AUTOMOC ON)
    set_property(TARGET numidium-wizard PROPERTY AUTOUIC ON)
    set_property(TARGET numidium-wizard PROPERTY AUTOUIC_SEARCH_PATHS ui)
endif(USE_QT)
