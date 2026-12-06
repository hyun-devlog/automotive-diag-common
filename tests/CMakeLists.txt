enable_language(CXX) # C++ 켜기

include(FetchContent) # GoogleTest 내려 받기

# 무엇을 어디서 가져오는지
FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG        v1.17.0
    GIT_SHALLOW    TRUE
)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
set(BUILD_GMOCK   OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

# 테스트 실행 파일
add_executable(test_diag_common
    fake_can.cpp
    test_diag_common.cpp
    test_isotp.cpp
    test_isotp_tx.cpp
    test_isotp_rx.cpp
    test_isotp_loopback.cpp
)

# 실행 파일에 두 라이브러리를 연결
target_link_libraries(test_diag_common PRIVATE
    diag_common # test 대상 코드, PUBLIC으로 공개한 include/ 경로와 C11 요구가 자동으로 따라옴 
    GTest::gtest_main # GoogleTest 본체 + main() 함수 - 이 main()이 TEST()로 등록된 테스트 전부를 실행해줌
)

# test 코드는 C++17로 컴파일 
target_compile_features(test_diag_common PRIVATE cxx_std_17)
target_compile_options(test_diag_common PRIVATE -Wall -Wextra)

# test를 ctest에 등록
include(GoogleTest)
gtest_discover_tests(test_diag_common)