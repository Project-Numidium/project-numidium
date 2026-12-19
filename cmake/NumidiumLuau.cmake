# SPDX-License-Identifier: GPL-3.0-or-later
include(FetchContent)

set(NUMIDIUM_LUAU_REVISION 5d0e79e61d11ac01888802afabf2476d4e18a0f4)
FetchContent_Declare(luau
    GIT_REPOSITORY https://github.com/luau-lang/luau.git
    GIT_TAG ${NUMIDIUM_LUAU_REVISION}
    SOURCE_SUBDIR numidium-patched-build
)
FetchContent_MakeAvailable(luau)

set(luau_patched "${CMAKE_CURRENT_BINARY_DIR}/luau-patched")
file(COPY "${luau_SOURCE_DIR}/" DESTINATION "${luau_patched}"
    PATTERN ".git" EXCLUDE
    PATTERN "lua.h" EXCLUDE
    PATTERN "lvmexecute.cpp" EXCLUDE
    PATTERN "lmem.cpp" EXCLUDE
)
function(numidium_patch_luau path search replacement)
    file(READ "${luau_SOURCE_DIR}/${path}" contents)
    string(FIND "${contents}" "${search}" match)
    if(match EQUAL -1)
        message(FATAL_ERROR "Numidium's Luau patch no longer matches ${path}")
    endif()
    string(REPLACE "${search}" "${replacement}" contents "${contents}")
    file(CONFIGURE OUTPUT "${luau_patched}/${path}" CONTENT "${contents}" @ONLY)
endfunction()

numidium_patch_luau(VM/include/lua.h
    [=[    void (*onfree)(lua_State* L, void* block);]=]
    [=[    void (*onfree)(lua_State* L, void* block);

    // Numidium's instruction budget is shared by all coroutines in this VM.
    int instructionCountdown;
    void (*instruction)(lua_State* L);
    bool (*allowAllocation)(lua_State* L, size_t oldSize, size_t newSize);
    void (*reallocated)(lua_State* L, void* oldBlock, void* newBlock, size_t size);]=]
)
numidium_patch_luau(VM/src/lvmexecute.cpp
    [=[#if VM_USE_CGOTO
#define VM_CASE(op) CASE_##op:
#define VM_NEXT() goto*(SingleStep ? &&dispatch : kDispatchTable[LUAU_INSN_OP(*pc)])
#define VM_CONTINUE(op) goto* kDispatchTable[uint8_t(op)]
#else
#define VM_CASE(op) case op:
#define VM_NEXT() goto dispatch]=]
    [=[// Count one instruction per dispatch. VM_CONTINUE redispatches an opcode after LOP_BREAK.
#define VM_COUNT_INSTRUCTION() \
    { \
        auto& callbacks = L->global->cb; \
        if (callbacks.instructionCountdown > 0 && --callbacks.instructionCountdown == 0) \
            VM_PROTECT(L->ci->savedpc++; callbacks.instruction(L)); \
    }

#if VM_USE_CGOTO
#define VM_CASE(op) CASE_##op:
#define VM_NEXT() \
    { \
        VM_COUNT_INSTRUCTION(); \
        goto*(SingleStep ? &&dispatch : kDispatchTable[LUAU_INSN_OP(*pc)]); \
    }
#define VM_CONTINUE(op) goto* kDispatchTable[uint8_t(op)]
#else
#define VM_CASE(op) case op:
#define VM_NEXT() \
    { \
        VM_COUNT_INSTRUCTION(); \
        goto dispatch; \
    }]=]
)

# Luau's allocator owns pages. Check logical sizes before editing the heap and
# report both pointers only after a successful realloc so ownership survives it.
file(READ "${luau_SOURCE_DIR}/VM/src/lmem.cpp" luau_memory)
foreach(allocator luaM_new_ luaM_trynew_ luaM_newgco_ luaM_newgcocaged_ luaM_newgcotagged_ luaM_newgcofixed_ luaM_realloc_)
    string(REGEX MATCH "${allocator}\\(lua_State\\* L,[^
]*\\)
\\{[^}]*global_State\\* g = L->global" entry "${luau_memory}")
    if(NOT entry)
        message(FATAL_ERROR "Numidium's Luau allocation patch no longer matches ${allocator}")
    endif()
    set(old_size 0)
    set(new_size nsize)
    set(failure "luaD_throw(L, LUA_ERRMEM)")
    if(allocator STREQUAL "luaM_realloc_")
        set(old_size osize)
    elseif(allocator STREQUAL "luaM_newgcofixed_")
        set(new_size size)
    elseif(allocator STREQUAL "luaM_trynew_")
        set(failure "return nullptr")
    endif()
    string(REPLACE "${entry}"
        "${entry};
    if (LUAU_UNLIKELY(g->cb.allowAllocation && !g->cb.allowAllocation(L, ${old_size}, ${new_size})))
        ${failure}"
        luau_memory "${luau_memory}")
endforeach()
string(REPLACE
    "if (LUAU_UNLIKELY(!!g->cb.onfree) && block != NULL)"
    "if (LUAU_UNLIKELY(!g->cb.reallocated && !!g->cb.onfree) && block != NULL)"
    luau_memory "${luau_memory}")
string(REPLACE
    "if (LUAU_UNLIKELY(!!g->cb.onallocate))
    {
        g->cb.onallocate(L, result, osize, nsize, memcat, LUA_T_ALL, 0);"
    "if (LUAU_UNLIKELY(!!g->cb.reallocated))
    {
        g->cb.reallocated(L, block, result, nsize);
    }
    else if (LUAU_UNLIKELY(!!g->cb.onallocate))
    {
        g->cb.onallocate(L, result, osize, nsize, memcat, LUA_T_ALL, 0);"
    luau_memory "${luau_memory}")
file(CONFIGURE OUTPUT "${luau_patched}/VM/src/lmem.cpp" CONTENT "${luau_memory}" @ONLY)

set(LUAU_BUILD_CLI OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_WEB OFF CACHE BOOL "" FORCE)
set(LUAU_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(LUAU_EXTERN_C OFF CACHE BOOL "" FORCE)
add_subdirectory("${luau_patched}" "${CMAKE_CURRENT_BINARY_DIR}/luau-build" EXCLUDE_FROM_ALL)
target_compile_definitions(Luau.VM INTERFACE NUMIDIUM_LUAU_REVISION="${NUMIDIUM_LUAU_REVISION}")
