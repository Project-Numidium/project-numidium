# Check the client itself. The editor and some CPU asset libraries still have
# their own graphics dependencies, so inspecting the installation is ambiguous.
execute_process(
    COMMAND "${LINKER}" /dump /dependents "${CLIENT}"
    RESULT_VARIABLE status
    OUTPUT_VARIABLE imports
    ERROR_VARIABLE diagnostics
)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "Could not inspect ${CLIENT}\n${imports}\n${diagnostics}")
endif()
string(TOLOWER "${imports}" imports)
if(NOT imports MATCHES "vulkan-1[.]dll")
    message(FATAL_ERROR "Expected a Vulkan loader import in ${CLIENT}\n${imports}")
endif()
if(imports MATCHES "opengl32[.]dll|osg(db|viewer|ga|shadow|animation|particle|util)d?[.]dll")
    message(FATAL_ERROR "Found a retired graphics dependency in ${CLIENT}\n${imports}")
endif()
