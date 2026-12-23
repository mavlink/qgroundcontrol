include_guard(GLOBAL)

# Give target what BidAgreement.cc needs: the private headers of QGCCompression and libarchive's own. The target adds
# BidAgreement.cc itself, or has it already. If absolute paths of its sources follow, only those find the private
# headers
function(qgc_add_bid_agreement target)
    set(_private_headers ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../../../src/Utilities/Compression/private)
    target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_FUNCTION_LIST_DIR})
    if(ARGN)
        set_property(
            SOURCE ${ARGN} TARGET_DIRECTORY ${target}
            APPEND
            PROPERTY INCLUDE_DIRECTORIES ${_private_headers}
        )
    else()
        target_include_directories(${target} PRIVATE ${_private_headers})
    endif()
    target_link_libraries(
        ${target}
        PRIVATE
            LibArchive::LibArchive
            QGCCompression
    )
    if(TARGET archive_static)
        target_compile_definitions(${target} PRIVATE LIBARCHIVE_STATIC)
    endif()
endfunction()
