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

static void IsoTp_HandleSingleFrame(IsoTp_Link    *link,
                                    const uint8_t *data,
                                    uint8_t        dlc)
{
    // PCI의 하위 4비트만 남김 
    const uint8_t len = (uint8_t)(data[0] & 0x0FU);

    // len == 0U : 길이가 0인 SF
    // len > ISOTP_SF_MAX_DATA : 하위 4비트는 15까지 될 수 있는데, 클래식 CAN SF는 7이 최대
    // len + 1U > dlc : PCI가 말한 길이만큼 실제로 받지 않은 경우
    // 오류를 기록하지 않고 무시하는 이유는 버스에 잡음 프레임이 섞일 때마다 오류를 기록하면 진짜 오류가 묻힘
    if ((len == 0U) || (len > ISOTP_SF_MAX_DATA) || ((uint8_t)(len + 1U) > dlc)) {
        return;   /* invalid SF: ignore */
    }

    // 쓰는 쪽이 ru_buf를 7 바이트보다 작게 줬을 경우 (그대로 복사할 경우 버퍼 밖에 씀)
    // 잡음이 아닌 설정 문제로 오류로 기록
    if (len > link->rx_buf_size) {
        link->last_error = ISOTP_ERR_OVERFLOW;
        return;
    }

    // PCI(0번) 건너뛰고 1번 부터 len 바이트만 복사, 뒤의 padding은 복사하지 않음
    // 길이를 기억하고 COMPLETE로 변경, UDS가 가져갈 때까지 이 메시지는 보호됨
    memcpy(link->rx_buf, &data[1], len);
    link->rx_len   = len;
    link->rx_state = ISOTP_RX_COMPLETE;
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

void IsoTp_OnCanFrame(IsoTp_Link    *link,
                      const uint8_t *data,
                      uint8_t        dlc,
                      uint32_t       now_ms)
{
    (void)now_ms;   /* used for N_Cr / FC handling in later steps */

    // dlc == 0이면 PCI 조차 없엇 data[0]을 읽으면 안됨 (읽기 전에 막기)
    if ((link == NULL) || (data == NULL) || (dlc == 0U)) {
        return;
    }

    // 상위 4비트를 오른쪽으로 4칸 밀어서 0~15 값으로 만들기 
    const uint8_t pci_type = (uint8_t)(data[0] >> 4);

    // PCI 종류에 따라 송신/수신 상태 머신으로 나눠 보냄 
    switch (pci_type) {
    case ISOTP_PCI_TYPE_SF:
        if (link->rx_state == ISOTP_RX_IDLE) {
            // rx_state == ISOTP_RX_IDLE 일 때만 SF 처리
            // COMPLETE이면 UnreadMessageIsNotOverwritten 테스트 통과
            IsoTp_HandleSingleFrame(link, data, dlc);
        }
        break;

    default:
        // 아직 구현 안 한 종류와 정의되지 않은 종류는 무시
        /* FF, CF, FC: handled in later steps */
        break;
    }
}

IsoTp_Result IsoTp_Receive(IsoTp_Link *link,
                           uint8_t    *out,
                           uint16_t    out_size,
                           uint16_t   *out_len)
{
    if ((link == NULL) || (out == NULL) || (out_len == NULL)) {
        return ISOTP_ERR_PARAM;
    }

    // NULL 검사 직후 어떤 결과든 일단 길이 0으로 설정
    // NO_DATA나 OVERFLOW일 때도 out_len 에 쓰레기 값이 남지 않음 
    *out_len = 0U;

    // 완성된 메시지가 없으면 바로 돌아감. 오류가 아닌 아직 없음 상태 
    if (link->rx_state != ISOTP_RX_COMPLETE) {
        return ISOTP_NO_DATA;
    }

    // UDS 배열이 작으면 거절, 상태는 COMPLETE 그대로 - 그래서 다시 받을 수 있음
    if (link->rx_len > out_size) {
        return ISOTP_ERR_OVERFLOW;
    }

    // 복사해 주고 IDLE로 돌아가기
    // 이제 다음 메시지를 받을 수 있음 (MessageIsReadOnlyOnce)
    // rx_buf 내용은 지우지 않음. 상태가 IDLE이면 그 내용은 의미가 없고, 다음 메시지가 덮어씀
    memcpy(out, link->rx_buf, link->rx_len);
    *out_len = link->rx_len;

    link->rx_len   = 0U;
    link->rx_state = ISOTP_RX_IDLE;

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