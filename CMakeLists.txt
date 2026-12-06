# CMake로 이 라이브러리는 이 소스로 만들고, 이 헤더 경로를 공개한다를 적어두는 것

cmake_minimum_required(VERSION 3.21)

project(automotive_diag_common
    VERSION 0.1.0
    LANGUAGES C
) 

add_library(diag_common STATIC
    src/diag_common.c
    src/isotp.c
)

target_include_directories(diag_common PUBLIC include)
target_compile_features(diag_common PUBLIC c_std_11)

if(PROJECT_IS_TOP_LEVEL)
    target_compile_options(diag_common PRIVATE 
        -Wall 
        -Wextra 
        -Werror
    )

    enable_testing()        # ctest 사용할 수 있게 함
    add_subdirectory(tests) # tests/CMakeLists.txt를 읽어서 빌드에 포함시킴
endif()