/*
링크 2개 연결: 진단기 <-> ECU 왕복

송신 링크가 실제로 보낸 프레임을 수신 링크에 그대로 넣어서, 메시지가 원래대로 복원되는가?
*/
#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

#include "fake_can.h"
#include "isotp.h"

namespace
{

constexpr uint32_t kTesterTxCanId = 0x7E0U;
constexpr uint32_t kEcuTxCanId = 0x7E8U;

}  // namespace

class IsoTpLoopbackTest : public ::testing::Test
{
protected:
  void SetUp() override
  {
    const IsoTp_Config tester_cfg = fake_can::MakeConfig(kTesterTxCanId, &tester_log_);
    const IsoTp_Config ecu_cfg = fake_can::MakeConfig(kEcuTxCanId, &ecu_log_);

    ASSERT_EQ(ISOTP_OK, IsoTp_Init(&tester_, &tester_cfg, tester_tx_, static_cast<uint16_t>(sizeof(tester_tx_)),
                                   tester_rx_, static_cast<uint16_t>(sizeof(tester_rx_))));
    ASSERT_EQ(ISOTP_OK, IsoTp_Init(&ecu_, &ecu_cfg, ecu_tx_, static_cast<uint16_t>(sizeof(ecu_tx_)), ecu_rx_,
                                   static_cast<uint16_t>(sizeof(ecu_rx_))));
  }

  // Deliver() : CAN 버스 역할
  // 한쪽이 보낸 프레임을 순서대로 상대 링크의 OnCanFrame()에 넣어줌. 실제로는 CAN 버스(또는 UART)가 하는 일
  static void Deliver(fake_can::FrameLog* from, IsoTp_Link* to, uint32_t now_ms = 0U)
  {
    for (size_t i = 0U; i < from->count; i++)
    {
      IsoTp_OnCanFrame(to, from->frames[i].data, from->frames[i].dlc, now_ms);
    }
    from->count = 0U;
  }

  // ReceiveAll(): 실패하면 vector를 돌려줌
  static std::vector<uint8_t> ReceiveAll(IsoTp_Link* link)
  {
    std::vector<uint8_t> buffer(64U);
    uint16_t len = 0U;

    if (IsoTp_Receive(link, buffer.data(), static_cast<uint16_t>(buffer.size()), &len) != ISOTP_OK)
    {
      return {};
    }
    buffer.resize(len);
    return buffer;
  }

  fake_can::FrameLog tester_log_ = {};
  fake_can::FrameLog ecu_log_ = {};

  IsoTp_Link tester_ = {};
  IsoTp_Link ecu_ = {};

  uint8_t tester_tx_[64] = {};
  uint8_t tester_rx_[64] = {};
  uint8_t ecu_tx_[64] = {};
  uint8_t ecu_rx_[64] = {};
};

TEST_F(IsoTpLoopbackTest, SingleFrameRequestAndResponse)
{
  const std::vector<uint8_t> request = { 0x3E, 0x00 };
  const std::vector<uint8_t> response = { 0x7E, 0x00 };

  ASSERT_EQ(ISOTP_OK, IsoTp_Send(&tester_, request.data(), static_cast<uint16_t>(request.size()), 0U));
  ASSERT_EQ(1U, tester_log_.count);
  EXPECT_EQ(kTesterTxCanId, tester_log_.frames[0].can_id);

  Deliver(&tester_log_, &ecu_);
  EXPECT_EQ(request, ReceiveAll(&ecu_));

  ASSERT_EQ(ISOTP_OK, IsoTp_Send(&ecu_, response.data(), static_cast<uint16_t>(response.size()), 0U));
  ASSERT_EQ(1U, ecu_log_.count);
  EXPECT_EQ(kEcuTxCanId, ecu_log_.frames[0].can_id);

  Deliver(&ecu_log_, &tester_);
  EXPECT_EQ(response, ReceiveAll(&tester_));
}