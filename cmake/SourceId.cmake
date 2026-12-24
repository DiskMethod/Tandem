# Independent of checkout location, line endings, timestamps and version control.
# The launcher and DLL share a diagnostic stamp. A test edit is not a
# different game build; a change to either half of the local protocol is.
function(tandem_source_id result)
    file(GLOB_RECURSE inputs CONFIGURE_DEPENDS RELATIVE "${PROJECT_SOURCE_DIR}"
        "src/*.c" "src/*.h" "src/*.inc" "launcher/*.go")
    list(FILTER inputs EXCLUDE REGEX "_test[.]go$")
    list(APPEND inputs "go.mod" "go.sum" "launcher/tandem.me3"
        "launcher/tandem-armoury.me3" "launcher/tandem-inferno.me3")
    list(SORT inputs)
    set(manifest "")
    foreach(name IN LISTS inputs)
        set(file "${PROJECT_SOURCE_DIR}/${name}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
        file(READ "${file}" body)
        string(REPLACE "\r\n" "\n" body "${body}")
        string(SHA256 digest "${body}")
        string(APPEND manifest "${name}:${digest}\n")
    endforeach()
    string(SHA256 identity "${manifest}")
    string(SUBSTRING "${identity}" 0 10 short)
    set(${result} "${short}" PARENT_SCOPE)
endfunction()
