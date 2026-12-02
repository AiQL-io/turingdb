set(SAMPLE_NAME index_bench)
set(SOURCES main.cpp)

set(${SAMPLE_NAME}_EXCLUDE_FROM_CI 1 PARENT_SCOPE)

turing_sample(${SAMPLE_NAME} ${SOURCES})

target_link_libraries(${SAMPLE_NAME} PRIVATE
    turing_db_storage_s
    turing_db_jobs_s
    turing_db_io_fs_s
    turing_common_s
    argparse
    spdlog
)
