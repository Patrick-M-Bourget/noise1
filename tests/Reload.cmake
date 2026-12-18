# A real process boundary. Only the host state, preset and deterministic
# references cross it. Keep test data inside this build directory.
string(RANDOM LENGTH 12 token)
set(folder "${CMAKE_CURRENT_BINARY_DIR}/noise1-reload-${token}")
file(MAKE_DIRECTORY "${folder}")
foreach(phase IN ITEMS write read)
    file(WRITE "${folder}/reload.phase" "${phase}")
    execute_process(COMMAND "${processor}" "[.reload]"
        WORKING_DIRECTORY "${folder}" COMMAND_ERROR_IS_FATAL ANY)
endforeach()
file(REMOVE_RECURSE "${folder}")
