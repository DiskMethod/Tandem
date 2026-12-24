# Zig supplies both the compiler and the target Windows headers/libraries.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64)
find_program(ZIG_COMPILER zig REQUIRED)
set(CMAKE_C_COMPILER "${ZIG_COMPILER}" cc -target x86_64-windows-gnu)
set(CMAKE_RC_COMPILER "${ZIG_COMPILER}")
set(CMAKE_RC_COMPILER_ARG1 rc)
set(CMAKE_USER_MAKE_RULES_OVERRIDE_C "${CMAKE_CURRENT_LIST_DIR}/zig-rules.cmake")
