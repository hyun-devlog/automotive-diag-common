/*
ECU 쪽에서 진단기의 요청을 받음
*/
#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "fake_can.h"
#include "isotp.h"

namespace
{

// ECU가 보낼 때 쓰는 ID (ECU -> 진단기)
constexpr uint32_t kEcuTxCanId = 0x7E8U;
constexpr uint16_t kOutSize = 64U;

}  // namespace

class IsoTpRxTest : public ::testing::Test
{
protected:
  void SetUp() override
  {
    const IsoTp_Config config = fake_can::MakeConfig(kEcuTxCanId, &log_);

    ASSERT_EQ(ISOTP_OK, IsoTp_Init(&link_, &config, tx_buf_, static_cast<uint16_t>(sizeof(tx_buf_)), rx_buf_,
                                   static_cast<uint16_t>(sizeof(rx_buf_))));
  }

  // 프레임이 도착했다라는 흉내
  void Feed(const std::vector<uint8_t>& frame, uint32_t now_ms = 0U)
  {
    // 실제 보드에서 UART 링크 계층이 하는 일
    // frame.data(): vector 안의 배열 시작 주소
    // frame.size(): dlc
    IsoTp_OnCanFrame(&link_, frame.data(), static_cast<uint8_t>(frame.size()), now_ms);
  }

  // UDS가 메시지를 가져간다는 흉내
  IsoTp_Result ReceiveInto(std::vector<uint8_t>* message, uint16_t out_size = kOutSize)
  {
    std::vector<uint8_t> buffer(out_size);
    uint16_t len = 0U;

    const IsoTp_Result result = IsoTp_Receive(&link_, buffer.data(), out_size, &len);

    buffer.resize(len);
    *message = buffer;
    return result;
  }

  fake_can::FrameLog log_ = {};
  IsoTp_Link link_ = {};
  uint8_t tx_buf_[64] = {};
  uint8_t rx_buf_[64] = {};
};

TEST_F(IsoTpRxTest, SingleFrameIsReceived)
// SingleFrameIsReceived: IDLE + SF -> COMPLETE, Receive() -> OK
// 기본 동작. PCI 03 을 제거하고 3 바이트만 남는지, padding CC가 따라오지 않는지, SF 수신은 아무것도 보내지 않음
{
  Feed({ 0x03, 0x19, 0x02, 0xFF, 0xCC, 0xCC, 0xCC, 0xCC });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_OK, ReceiveInto(&message));

  const std::vector<uint8_t> expected = { 0x19, 0x02, 0xFF };
  EXPECT_EQ(expected, message);
  EXPECT_EQ(0U, log_.count);
}

TEST_F(IsoTpRxTest, SingleFrameSevenBytes)
// SingleFrameSevenBytes: 경계값 - 송신 때처럼 최대 길이 7 바이트
{
  Feed({ 0x07, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07 });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_OK, ReceiveInto(&message));

  const std::vector<uint8_t> expected = { 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07 };
  EXPECT_EQ(expected, message);
}

TEST_F(IsoTpRxTest, NoDataBeforeAnyFrame)
// NoDataBeforeAnyFrame: IDLE + Receive() -> NO_DATA - 메인 루프에서 매번 물어볼 때 대부분은 이 경우
{
  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_NO_DATA, ReceiveInto(&message));
  EXPECT_TRUE(message.empty());
}

TEST_F(IsoTpRxTest, MessageIsReadOnlyOnce)
// MessageIsReadOnlyOnce: COMPLETE + Receive() -> IDLE
// 한 번 가져가면 사라져야 함. 안 그러면 UDS가 같은 요청을 두 번 처리함
{
  Feed({ 0x02, 0x3E, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_OK, ReceiveInto(&message));
  EXPECT_EQ(ISOTP_NO_DATA, ReceiveInto(&message));
}

TEST_F(IsoTpRxTest, UnreadMessageIsNotOverwritten)
// UnreadMessageIsNotOverwritten: COMPLETE + 새 프레임 -> 무시
{
  Feed({ 0x02, 0x3E, 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC });
  Feed({ 0x03, 0x22, 0xF1, 0x90, 0xCC, 0xCC, 0xCC, 0xCC });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_OK, ReceiveInto(&message));

  const std::vector<uint8_t> expected = { 0x3E, 0x00 };
  EXPECT_EQ(expected, message);
}

TEST_F(IsoTpRxTest, ZeroLengthSingleFrameIsIgnored)
// ZeroLengthSingleFrameIsIgnored: 잘못된 SF
// 길이 0인 SF는 규격상 무효
{
  Feed({ 0x00, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC, 0xCC });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_NO_DATA, ReceiveInto(&message));
}

TEST_F(IsoTpRxTest, SingleFrameLengthAboveSevenIsIgnored)
// SingleFrameLengthAboveSevenIsIgnored: 실제로 버스에서 볼 수 있는 프레임
// 클래식 CAN 8 바이트에 PCI가 SF, 길이 8 이라고 주장하는 잘못된 프레임
{
  Feed({ 0x08, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07 });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_NO_DATA, ReceiveInto(&message));
}

TEST_F(IsoTpRxTest, SingleFrameLengthAboveSevenIsIgnoredEvenWithLongDlc)
// SingleFrameLengthAboveSevenIsIgnoredEvenWithLongDlc: DLC를 12로 만들어서, DLC 검사를 일부러 통과
// len > 7 검사만이 이 프레임을 막을 수 있음
{
  Feed({ 0x08, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0xCC, 0xCC, 0xCC });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_NO_DATA, ReceiveInto(&message));
}

TEST_F(IsoTpRxTest, SingleFrameLongerThanDlcIsIgnored)
// SingleFrameLongerThanDlcIsIgnored: 잘못된 SF
// PCI는 5 바이트 라는데 실제 온 건 4 바이트(DLC 4), 그대로 믿고 복사하면 받지 않은 메모리를 읽음
// 외부에서 들어오는 값은 믿지 않고 검사
{
  Feed({ 0x05, 0x01, 0x02, 0x03 });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_NO_DATA, ReceiveInto(&message));
}

TEST_F(IsoTpRxTest, ConsecutiveFrameWhileIdleIsIgnored)
// ConsecutiveFrameWhileIdleIsIgnored: IDLE + CF -> 무시 - FF 없이 CF가 오면 기다리던 게 아님
{
  Feed({ 0x21, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07 });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_NO_DATA, ReceiveInto(&message));
}

TEST_F(IsoTpRxTest, OutputBufferTooSmallKeepsMessage)
// OutputBufferTooSmallKeepsMessage: Receive()의 버퍼 검사 - UDS 배열이 너무 작으면 거절하되 메시지는 버리지 않음
// 더 큰 배열로 다시 받을 수 있음
{
  Feed({ 0x03, 0x19, 0x02, 0xFF, 0xCC, 0xCC, 0xCC, 0xCC });

  std::vector<uint8_t> message;
  EXPECT_EQ(ISOTP_ERR_OVERFLOW, ReceiveInto(&message, 2U));
  EXPECT_TRUE(message.empty());

  EXPECT_EQ(ISOTP_OK, ReceiveInto(&message));
  const std::vector<uint8_t> expected = { 0x19, 0x02, 0xFF };
  EXPECT_EQ(expected, message);
}