set(suite "${ARK_SOURCE_DIR}/benchmarks/agent_read_recovery_v1.json")
file(READ "${suite}" definition)
string(JSON count LENGTH "${definition}" cases)
math(EXPR last "${count} - 1")
string(RANDOM LENGTH 24 nonce)
set(run "${CMAKE_CURRENT_BINARY_DIR}/agent-read-recovery/${nonce}")
file(MAKE_DIRECTORY "${run}")
foreach(index RANGE ${last})
  string(JSON case_id GET "${definition}" cases ${index} id)
  execute_process(COMMAND "${CMAKE_COMMAND}" -E env
    "ARK_MEMORY_DIRECTORY=${run}/${case_id}-memory" "ARK_NATIVE_CACHE_DIRECTORY=${run}/${case_id}-cache"
    "${BENCHMARK}" --suite "${suite}" --config "${ARK_SOURCE_DIR}/benchmarks/offline.json"
    --strategies Single --repetitions 1 --cases "${case_id}" --out "${run}/${case_id}.jsonl"
    COMMAND_ERROR_IS_FATAL ANY)
endforeach()
