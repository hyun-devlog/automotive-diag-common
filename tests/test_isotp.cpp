#include <gtest/gtest.h>

#include "isotp.h"

/*
PayloadSizesMatchClassicCan: 데이터 크기가 8 바이트에서 PCI를 뺀 값이라는 관계를 확인
*/
TEST(IsoTpHeader, PayloadSizesMatchClassicCan)
{
  EXPECT_EQ(8U, ISOTP_CAN_DL);
  EXPECT_EQ(ISOTP_CAN_DL - 1U, ISOTP_SF_MAX_DATA);
  EXPECT_EQ(ISOTP_CAN_DL - 2U, ISOTP_FF_DATA);
  EXPECT_EQ(ISOTP_CAN_DL - 1U, ISOTP_CF_DATA);
}

/*
MaxLengthIsTwelveBits: 4095가 12비트 최대값과 같은지 확인
*/
TEST(IsoTpHeader, MaxLengthIsTwelveBits)
{
  EXPECT_EQ(0x0FFFU, ISOTP_MAX_MSG_LEN);
}

/*
OkIsZero: if (result != ISOTP_OK) 관례가 성립하려면 ISOTP_OK가 0이어야 함.
*/
TEST(IsoTpHeader, OkIsZero)
{
  EXPECT_EQ(0, static_cast<int>(ISOTP_OK));
}