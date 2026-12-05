#include <gtest/gtest.h>  // GoogleTest의 모든 기능 있는 헤더

#include "diag_common.h"

TEST(DiagCommon, VersionIs010)  // TEST(테스트 묶음, 테스트 이름 - 이름은 CamelCase로 작성)
{
  // EXPECT_STREQ(기대값, 실제값) - 두 C 문자열이 같은지 비교
  EXPECT_STREQ("0.1.0", DiagCommon_GetVersion());
}