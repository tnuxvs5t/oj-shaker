if(NOT EXISTS "${BUNDLE}" OR NOT EXISTS "${BUNDLE}.map.json")
    message(FATAL_ERROR "profile extension bundle or source map is missing")
endif()

file(READ "${BUNDLE}" CONTENT)
string(FIND "${CONTENT}" "__int128" TYPE_POSITION)
if(TYPE_POSITION EQUAL -1)
    message(FATAL_ERROR "profile bundle dropped the reachable __int128 declaration")
endif()

file(READ "${BUNDLE}.map.json" EVIDENCE)
string(JSON POLICY GET "${EVIDENCE}" portability_policy)
string(JSON EXTENSION GET "${EVIDENCE}" compiler_extensions 0)
if(NOT "${POLICY}" STREQUAL "compiler-profile" OR
   NOT "${EXTENSION}" STREQUAL "__int128")
    message(FATAL_ERROR
        "invalid profile evidence: policy=${POLICY}, extension=${EXTENSION}")
endif()
