if(NOT EXISTS "${BUNDLE}")
    message(FATAL_ERROR "Nitori slice bundle does not exist: ${BUNDLE}")
endif()

file(READ "${BUNDLE}" CONTENT)
file(SIZE "${BUNDLE}" SIZE)

foreach(REQUIRED "struct nview" "constexpr auto nrange" "constexpr auto nreverse")
    string(FIND "${CONTENT}" "${REQUIRED}" POSITION)
    if(POSITION EQUAL -1)
        message(FATAL_ERROR "reachable declaration is missing: ${REQUIRED}")
    endif()
endforeach()

foreach(FORBIDDEN "struct nfenwick" "struct ngraph" "nmulmod64" "__int128" "__uint128_t")
    string(FIND "${CONTENT}" "${FORBIDDEN}" POSITION)
    if(NOT POSITION EQUAL -1)
        message(FATAL_ERROR "unreachable declaration/token survived: ${FORBIDDEN}")
    endif()
endforeach()

string(REGEX MATCHALL "#include <[^>]+>" HEADERS "${CONTENT}")
list(LENGTH HEADERS HEADER_COUNT)
if(HEADER_COUNT GREATER 12)
    message(FATAL_ERROR
        "standard-header minimization regressed beyond its budget: ${HEADER_COUNT}: ${HEADERS}")
endif()
foreach(REQUIRED_HEADER compare functional iterator type_traits utility)
    list(FIND HEADERS "#include <${REQUIRED_HEADER}>" HEADER_INDEX)
    if(HEADER_INDEX EQUAL -1)
        message(FATAL_ERROR "required standard header is missing: ${REQUIRED_HEADER}")
    endif()
endforeach()

if(SIZE GREATER 6000)
    message(FATAL_ERROR "Nitori slice is still too large: ${SIZE} bytes")
endif()

set(MAP "${BUNDLE}.map.json")
if(NOT EXISTS "${MAP}")
    message(FATAL_ERROR "declaration evidence map does not exist: ${MAP}")
endif()
file(READ "${MAP}" EVIDENCE)
string(JSON FORMAT GET "${EVIDENCE}" format)
string(JSON RETAINED GET "${EVIDENCE}" slice retained_declarations)
string(JSON TOTAL GET "${EVIDENCE}" slice total_declarations)
if(NOT FORMAT EQUAL 2 OR RETAINED GREATER_EQUAL TOTAL)
    message(FATAL_ERROR
        "invalid declaration evidence: format=${FORMAT}, retained=${RETAINED}, total=${TOTAL}")
endif()
string(REGEX MATCH "(semantic reference|referenced symbol) nrange" NRange_REASON
    "${EVIDENCE}")
if(NOT NRange_REASON)
    message(FATAL_ERROR "source map lacks the nrange retention reason")
endif()

message(STATUS
    "Nitori slice audit passed: ${SIZE} bytes, ${RETAINED}/${TOTAL} declarations, ${HEADER_COUNT} headers")
