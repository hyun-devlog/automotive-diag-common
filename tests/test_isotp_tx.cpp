#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "fake_can.h"
#include "isotp.h"

namespace
{
// constexpr: 컴파일할 때 값이 정해지는 상수
// k로 시작: Google의 C++ 스타일의 상수 이름 규칙
constexpr uint32_t kTxCanId = 0x7E0U;

}  // namespace

class IsoTpTxTest : public ::testing::Test
{
protected:
  void SetUp() override
  {
    const IsoTp_Config config = fake_can::MakeConfig(kTxCanId, &log_);

    ASSERT_EQ(ISOTP_OK, IsoTp_Init(&link_, &config, tx_buf_, static_cast<uint16_t>(sizeof(tx_buf_)), rx_buf_,
                                   static_cast<uint16_t>(sizeof(rx_buf_))));
  }

  fake_can::FrameLog log_ = {};
  IsoTp_Link link_ = {};
  uint8_t tx_buf_[64] = {};
  uint8_t rx_buf_[64] = {};
};

// TEST_F : F = Fixture, 첫번째 인자에서 픽스처 클래스 이름을 쓰면, 테스트 안에서 link_, log_ 바로 사용 가능
TEST_F(IsoTpTxTest, SingleFrameThreeBytes)
// SingleFrameThreeBytes : 기본 동작 - PCI (SF + 길이 3), 내용, 패딩, ID 모두 확인
{
  const uint8_t request[] = { 0x19, 0x02, 0xFF };

  EXPECT_EQ(ISOTP_OK, IsoTp_Send(&link_, request, static_cast<uint16_t>(sizeof(request)), 0U));

  ASSERT_EQ(1U, log_.count);
  EXPECT_EQ(kTxCanId, log_.frames[0].can_id);
  EXPECT_EQ(ISOTP_CAN_DL, log_.frames[0].dlc);

  const std::vector<uint8_t> expected = { 0x03, 0x19, 0x02, 0xFF, 0xCC, 0xCC, 0xCC, 0xCC };
  EXPECT_EQ(expected, Bytes(log_.frames[0]));
}

TEST_F(IsoTpTxTest, SingleFrameSevenBytesHasNoPadding)
// SingleFrameSevenBytesHasNoPadding : 경계값 - SF에 들어가는 최대 길이. padding이 0 바이트인 경우
{
  const uint8_t payload[] = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07 };

  EXPECT_EQ(ISOTP_OK, IsoTp_Send(&link_, payload, static_cast<uint16_t>(sizeof(payload)), 0U));

  ASSERT_EQ(1U, log_.count);
  const std::vector<uint8_t> expected = { 0x07, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07 };
  EXPECT_EQ(expected, Bytes(log_.frames[0]));
}

TEST_F(IsoTpTxTest, SingleFrameLeavesTxIdle)
// SingleFrameLeavesTxIdle : SF는 한번에 끝나서 상태가 IDLE로 남아야 함. 남지 않으면 다음 Send()가 BUSY로 거절됨
{
  const uint8_t request[] = { 0x3E, 0x00 };

  EXPECT_EQ(ISOTP_OK, IsoTp_Send(&link_, request, static_cast<uint16_t>(sizeof(request)), 0U));

  EXPECT_FALSE(IsoTp_IsTxBusy(&link_));
}

TEST_F(IsoTpTxTest, ZeroLengthIsRejected)
// ZeroLengthIsRejected : 길이 0인 SF는 규격상 잘못된 프레임
{
  const uint8_t dummy[] = { 0x00 };

  EXPECT_EQ(ISOTP_ERR_PARAM, IsoTp_Send(&link_, dummy, 0U, 0U));
  EXPECT_EQ(0U, log_.count);
}

TEST_F(IsoTpTxTest, NullDataIsRejected)
// NullDataIsRejected: NULL을 그대로 memcpy하면 프로그램이 죽음
{
  EXPECT_EQ(ISOTP_ERR_PARAM, IsoTp_Send(&link_, nullptr, 3U, 0U));
  EXPECT_EQ(0U, log_.count);
}

TEST_F(IsoTpTxTest, SendCallbackFailureIsReported)
{
  // 준비 - Arrange
  const uint8_t request[] = { 0x19, 0x02, 0xFF };
  log_.fail = true;

  // 실행 - Act
  EXPECT_EQ(ISOTP_ERR_SEND, IsoTp_Send(&link_, request, static_cast<uint16_t>(sizeof(request)), 0U));

  // 확인 - Assert
  EXPECT_EQ(0U, log_.count);
  EXPECT_EQ(ISOTP_ERR_SEND, IsoTp_GetLastError(&link_));
  EXPECT_FALSE(IsoTp_IsTxBusy(&link_));
}