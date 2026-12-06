#ifndef FAKE_CAN_H
#define FAKE_CAN_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "isotp.h"

namespace fake_can
{

constexpr size_t kMaxFrames = 16U;

struct SentFrame
{
  uint32_t can_id;
  uint8_t data[ISOTP_CAN_DL];
  uint8_t dlc;
};

struct FrameLog
{
  SentFrame frames[kMaxFrames];
  size_t count;
  bool fail;
};

bool Send(void* user_ctx, uint32_t can_id, const uint8_t* data, uint8_t dlc);

std::vector<uint8_t> Bytes(const SentFrame& frame);

IsoTp_Config MakeConfig(uint32_t tx_can_id, FrameLog* log);

}  // namespace fake_can

#endif /* FAKE_CAN_H */