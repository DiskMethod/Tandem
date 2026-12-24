# The game module is intentionally independent of all test drivers.
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "The module requires Clang targeting Windows x64.")
endif()

set(module_sources
    src/game/module.c
    src/game/state.c
    src/game/world_sample.c
    src/game/update_step.c
    src/game/guest.c
    src/game/gait.c
    src/game/pose.c
    src/runtime/runtime.c
    src/runtime/dispatch.c
    src/runtime/read.c
    src/network/transport.c
    src/pilot/seat.c
    src/pilot/pilot.c
    src/pilot/movement/graph.c
    src/pilot/weapons/launch.c
    src/pilot/combat/damage.c
    src/pilot/combat/revival.c
    src/pilot/camera/spectator.c
    src/assembly/assembly.c
    src/campaign/campaign.c
    src/world/world.c
    src/field/field.c
    src/recovery/bridge.c
    src/ui/squad.c
    src/ui/ac6/commands.c
    src/ui/ac6/game.c
    src/ui/menu.c
    src/ui/cockpit.c
    src/ui/display.c
    src/ui/paint.c)

# This is a source identifier for diagnostics, not a version or handshake.
# Include private fragments, even when they are not separate translation units.
include(cmake/SourceId.cmake)
tandem_source_id(source_id)
message(STATUS "Tandem v${PROJECT_VERSION} source: ${source_id}")


# Windows Properties, the launcher and the title screen use one version.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/build-id.txt" CONTENT "@PROJECT_VERSION@ @source_id@\n" @ONLY)
function(version_object kind output)
    set(assembly "${CMAKE_CURRENT_BINARY_DIR}/${kind}-version.s")
    separate_arguments(compiler_args NATIVE_COMMAND "${CMAKE_C_COMPILER_ARG1}")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${Python3_EXECUTABLE}" "${PROJECT_SOURCE_DIR}/tools/version.py"
            "${kind}" "${PROJECT_VERSION}" "${source_id}" "${assembly}"
        COMMAND "${CMAKE_C_COMPILER}" ${compiler_args} -c "${assembly}" -o "${output}"
        DEPENDS tools/version.py "${CMAKE_CURRENT_BINARY_DIR}/build-id.txt"
        BYPRODUCTS "${assembly}"
        VERBATIM)
endfunction()
set(module_info "${CMAKE_CURRENT_BINARY_DIR}/module-version.obj")
set(launcher_info "${CMAKE_CURRENT_BINARY_DIR}/launcher-version.syso")
version_object(module "${module_info}")
version_object(launcher "${launcher_info}")
set_source_files_properties("${module_info}" PROPERTIES EXTERNAL_OBJECT TRUE)
add_custom_target(module_resources DEPENDS "${module_info}")

# Isolate async SEH to short reads. The module verifies the emitted handler
# at runtime and falls back to the ordinary OS reader when unsupported.
set_source_files_properties(src/runtime/read.c PROPERTIES
    COMPILE_OPTIONS "-fms-extensions;-fexceptions;-Xclang;-fasync-exceptions")
# One entry per approved content set. Each game loads just one DLL.
# The title slot, registry and campaign stamp cannot change on a running client.
function(gameplay_module name gameplay)
    add_library(${name} MODULE ${module_sources} "${module_info}")
    add_dependencies(${name} module_resources)
    target_compile_definitions(${name} PRIVATE TANDEM_VERSION="${PROJECT_VERSION}"
        TANDEM_BUILD="${source_id}" TD_GAMEPLAY=${gameplay} TANDEM_GUARDED_COPY)
    target_compile_options(${name} PRIVATE -mcx16 "$<$<CONFIG:Release>:-O2;-g0>")
    target_link_options(${name} PRIVATE "$<$<CONFIG:Release>:-O2;-s>")
    target_link_libraries(${name} PRIVATE tandem_headers gdi32 user32 bcrypt)
    set_target_properties(${name} PROPERTIES PREFIX "")
endfunction()
gameplay_module(tandem 0)
gameplay_module(tandem-armoury 1)
gameplay_module(tandem-inferno 2)

# Both platforms use the same DLL. Compute its digest after linking, not
# at configure time. The module-only build has no Go dependency.
add_custom_target(launchers
    COMMAND "${CMAKE_COMMAND}"
        "-DMODULE=$<TARGET_FILE:tandem>"
        "-DARMOURY=$<TARGET_FILE:tandem-armoury>"
        "-DINFERNO=$<TARGET_FILE:tandem-inferno>"
        "-DSOURCE_ID=${source_id}"
        "-DRELEASE=${PROJECT_VERSION}"
        "-DLAUNCHER_INFO=${launcher_info}"
        -P "${CMAKE_CURRENT_LIST_DIR}/Launchers.cmake"
    DEPENDS tandem-armoury tandem-inferno tandem "${launcher_info}"
    BYPRODUCTS
        "windows/Tandem Files/Notices/rardecode-LICENSE.txt"
        "linux/Tandem Files/Notices/rardecode-LICENSE.txt"
        "windows/Start Tandem.exe" "windows/Tandem Files/Recover Campaign.exe"
        "windows/Tandem Files/tandem.dll" "windows/Tandem Files/tandem.me3"
        "windows/Tandem Files/tandem-armoury.dll" "windows/Tandem Files/tandem-armoury.me3"
        "windows/Tandem Files/tandem-inferno.dll" "windows/Tandem Files/tandem-inferno.me3"
        "linux/Start Tandem" "linux/Tandem Files/Recover Campaign"
        "linux/Tandem Files/tandem.dll" "linux/Tandem Files/tandem.me3"
        "linux/Tandem Files/tandem-armoury.dll" "linux/Tandem Files/tandem-armoury.me3"
        "linux/Tandem Files/tandem-inferno.dll" "linux/Tandem Files/tandem-inferno.me3"
    VERBATIM)
