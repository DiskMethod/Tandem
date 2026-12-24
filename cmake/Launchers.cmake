# This builds Tandem's own binaries, not a distribution of ME3 or the game.
find_program(GO_EXECUTABLE go REQUIRED)
get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
file(SHA256 "${MODULE}" module_hash)
file(SHA256 "${ARMOURY}" armoury_hash)
file(SHA256 "${INFERNO}" inferno_hash)
set(flags "-X main.moduleSHA=${module_hash} -X tandem/launcher/internal/campaign.BuildID=${SOURCE_ID}")
string(APPEND flags " -X main.armourySHA=${armoury_hash} -X main.infernoSHA=${inferno_hash}")
string(APPEND flags " -X tandem/launcher/internal/campaign.Version=${RELEASE}")

function(build_launcher system suffix)
    message(STATUS "Building ${system} launcher and recovery tool for Tandem ${SOURCE_ID}")
    set(dest "${CMAKE_CURRENT_BINARY_DIR}/${system}")
    set(support "${dest}/Tandem Files")
    set(launcher "${dest}/Start Tandem${suffix}")
    file(MAKE_DIRECTORY "${support}/Notices" "${dest}/Mods")
    file(COPY_FILE "${root}/launcher/rardecode-LICENSE.txt" "${support}/Notices/rardecode-LICENSE.txt" ONLY_IF_DIFFERENT)
    set(work "${root}")
    if(system STREQUAL "windows")
        # Go expects .syso beside main.go. Build in a fresh directory so
        # generated Windows resources never land in the source package.
        set(work "${CMAKE_CURRENT_BINARY_DIR}/go-windows-${SOURCE_ID}")
        file(MAKE_DIRECTORY "${work}")
        file(COPY "${root}/go.mod" "${root}/go.sum" DESTINATION "${work}")
        file(COPY "${root}/launcher" DESTINATION "${work}" FILES_MATCHING PATTERN "*.go" PATTERN "*_test.go" EXCLUDE)
        file(COPY_FILE "${LAUNCHER_INFO}" "${work}/launcher/version_windows_amd64.syso")
        string(APPEND flags " -H windowsgui")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env "GOOS=${system}" GOARCH=amd64 CGO_ENABLED=0 GOWORK=off
            "${GO_EXECUTABLE}" build -trimpath -buildvcs=false -ldflags "${flags}"
            -o "${launcher}" ./launcher
        WORKING_DIRECTORY "${work}"
        COMMAND_ERROR_IS_FATAL ANY)

    # The program selects recovery by its name and parent folder. Keep the
    # two entry points identical and pair them with the DLL checked above.
    file(COPY_FILE "${launcher}" "${support}/Recover Campaign${suffix}" ONLY_IF_DIFFERENT)
    file(COPY_FILE "${MODULE}" "${support}/tandem.dll" ONLY_IF_DIFFERENT)
    file(COPY_FILE "${ARMOURY}" "${support}/tandem-armoury.dll" ONLY_IF_DIFFERENT)
    file(COPY_FILE "${INFERNO}" "${support}/tandem-inferno.dll" ONLY_IF_DIFFERENT)
    foreach(profile tandem tandem-armoury tandem-inferno)
        file(COPY_FILE "${root}/launcher/${profile}.me3" "${support}/${profile}.me3" ONLY_IF_DIFFERENT)
    endforeach()
endfunction()

build_launcher(windows ".exe")
build_launcher(linux "")
