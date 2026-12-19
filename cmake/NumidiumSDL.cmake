find_package(SDL3 3.4 CONFIG QUIET HINTS "${PROJECT_SOURCE_DIR}/deps/SDL3-3.4.22")
if(NOT TARGET SDL3::SDL3)
    include(FetchContent)
    set(sdl_url "https://github.com/libsdl-org/SDL/releases/download/release-3.4.22")
    if(MSVC)
        FetchContent_Declare(sdl3_sdk
            URL "${sdl_url}/SDL3-devel-3.4.22-VC.zip"
            URL_HASH SHA256=8e2abf2c6a0d91593b1cc9af6da5368f916da7fc8defae1bb1921247ba30954b
        )
        FetchContent_MakeAvailable(sdl3_sdk)
        find_package(SDL3 3.4 CONFIG REQUIRED PATHS "${sdl3_sdk_SOURCE_DIR}" NO_DEFAULT_PATH)
    else()
        FetchContent_Declare(SDL3
            URL "${sdl_url}/SDL3-3.4.22.tar.gz"
            URL_HASH SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
            EXCLUDE_FROM_ALL
        )
        set(SDL_TEST_LIBRARY OFF)
        set(SDL_STATIC ON)
        set(SDL_SHARED OFF)
        FetchContent_MakeAvailable(SDL3)
    endif()
endif()
