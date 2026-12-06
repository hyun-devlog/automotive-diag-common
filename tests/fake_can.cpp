#include "fake_can.h"

#include <cstring>

namespace fake_can
{

bool Send(void* user_ctx, uint32_t can_id, const uint8_t* data, uint8_t dlc)
{
  FrameLog* log = static_cast<FrameLog*>(user_ctx);

  if (log->fail)
  {
    return false;
  }

  if ((log->count >= kMaxFrames) || (dlc > ISOTP_CAN_DL))
  {
    return false;
  }

  SentFrame& frame = log->frames[log->count];
  frame.can_id = can_id;
  frame.dlc = dlc;
  std::memcpy(frame.data, data, dlc);
  log->count++;

  return true;
}

std::vector<uint8_t> Bytes(const SentFrame& frame)
{
  return std::vector<uint8_t>(frame.data, frame.data + frame.dlc);
}

IsoTp_Config MakeConfig(uint32_t tx_can_id, FrameLog* log)
{
  IsoTp_Config config = {};
  config.tx_can_id = tx_can_id;
  config.send_frame = Send;
  config.user_ctx = log;
  config.block_size = 0U;
  config.st_min = 0U;
  config.padding = ISOTP_DEFAULT_PADDING;
  config.n_bs_timeout_ms = ISOTP_DEFAULT_N_BS_MS;
  config.n_cr_timeout_ms = ISOTP_DEFAULT_N_CR_MS;
  return config;
}

}  // namespace fake_can