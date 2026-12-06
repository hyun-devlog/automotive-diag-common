#include "isotp.h"

#include <stddef.h>
#include <string.h>

/* ------------------------------------------------------------------
Internal helpers
- 앞에서 used 바이트를 채운 프레임을 받아서, 나머지를 padding으로 채우고 보내기 
-------------------------------------------------------------------- */
static bool IsoTp_TransmitFrame(IsoTp_Link *link, uint8_t *frame, uint8_t used)
{
    for (uint8_t i = used; i < ISOTP_CAN_DL; i++) {
        // used부터 끝(7번)까지 padding으로 채우기
        frame[i] = link->config.padding;
    }

    // 설정에 등록된 송신함수 호출 - 센서 ECU에서는 UART 송신 함수 호출
    return link->config.send_frame(link->config.user_ctx,
                                   link->config.tx_can_id,
                                   frame,
                                   (uint8_t)ISOTP_CAN_DL);
}

/* ------------------------------------------------------------------
API
-------------------------------------------------------------------- */
IsoTp_Result IsoTp_Init(IsoTp_Link         *link,
                        const IsoTp_Config *config,
                        uint8_t            *tx_buf,
                        uint16_t            tx_buf_size,
                        uint8_t            *rx_buf,
                        uint16_t            rx_buf_size)
{
    // 잘못된 인자를 맨 앞에서 한 번에 거름: Fail-Safe 원칙 
    // config->send_frame == NULL : 송신 함수 없이 Send() 호출 시 NULL 함수 포인터를 호출, MCU가 HardFault로 멈춤
    if ((link == NULL) || (config == NULL) || (config->send_frame == NULL) ||
        (tx_buf == NULL) || (tx_buf_size == 0U) ||
        (rx_buf == NULL) || (rx_buf_size == 0U)) {
        return ISOTP_ERR_PARAM;
    }

    // 링크 구조체 전체를 0으로 지움
    // sizeof(*link) : 포인터가 가리키느 구조체 크기, 만약 sizeof(link)라고 쓰면 포인터 크기만 지워짐
    memset(link, 0, sizeof(*link));

    link->config      = *config;        // 설정 구조체 통째로 복사 
    link->tx_buf      = tx_buf;
    link->tx_buf_size = tx_buf_size;
    link->rx_buf      = rx_buf;
    link->rx_buf_size = rx_buf_size;
    link->tx_state    = ISOTP_TX_IDLE;
    link->rx_state    = ISOTP_RX_IDLE;
    link->last_error  = ISOTP_OK;

    return ISOTP_OK;
}

IsoTp_Result IsoTp_Send(IsoTp_Link    *link,
                        const uint8_t *data,
                        uint16_t       len,
                        uint32_t       now_ms)
{
    (void)now_ms;   /* used for multi-frame timing in the next step - 다음 단계(FF 송신 후 N_Bs 타이머 시작)에서 사용할 인자 */

    // NullDataIsRejected, ZeroLengthIsRejected 테스트가 확인하는 부분
    if ((link == NULL) || (data == NULL) || (len == 0U)) {
        return ISOTP_ERR_PARAM;
    }

    // WAIT_FC / SENDING_CF + Send() -> BUSY
    if (link->tx_state != ISOTP_TX_IDLE) {
        return ISOTP_BUSY;
    }

    // 이 줄이 없으면, 8 바이트 이상일 때 아래 memcpy가 frame 밖의 배열 사용
    if (len > ISOTP_SF_MAX_DATA) {
        return ISOTP_ERR_PARAM;   /* TODO: First Frame in the next step */
    }

    // 8 바이트 프레임을 스택에 만들기
    // 콜백이 내용을 복사하므로 함수가 끝나서 사라져도 괜찮음
    uint8_t frame[ISOTP_CAN_DL];
    frame[0] = (uint8_t)((ISOTP_PCI_TYPE_SF << 4) | len);
    // 내용은 1번 칸부터 복사, 0번은 PCI
    memcpy(&frame[1], data, len);

    // PCI 1 바이트 + 내용 을 넘겨서 나머지를 padding으로 채우고 보냄 
    if (!IsoTp_TransmitFrame(link, frame, (uint8_t)(1U + len))) {
        link->last_error = ISOTP_ERR_SEND;
        return ISOTP_ERR_SEND;
    }

    return ISOTP_OK;
}

bool IsoTp_IsTxBusy(const IsoTp_Link *link)
{
    return (link != NULL) && (link->tx_state != ISOTP_TX_IDLE);
}

IsoTp_Result IsoTp_GetLastError(const IsoTp_Link *link)
{
    if (link == NULL) {
        return ISOTP_ERR_PARAM;
    }
    return link->last_error;
}