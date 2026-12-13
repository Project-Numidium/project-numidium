# Use Luau's JSON writer without linking the type checker.
get_target_property(luau_source Luau.Ast SOURCE_DIR)
add_executable(luau-spec-export EXCLUDE_FROM_ALL
    main.cpp
    exporter.cpp exporter.hpp
    types.cpp
    "${luau_source}/Analysis/src/JsonEmitter.cpp"
)
target_include_directories(luau-spec-export PRIVATE "${luau_source}/Analysis/include")
target_link_libraries(luau-spec-export PRIVATE Luau.Ast)
set_target_properties(luau-spec-export PROPERTIES EXCLUDE_FROM_DEFAULT_BUILD TRUE)
