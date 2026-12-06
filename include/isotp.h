/*
ISO-TP가 왜 필요한가
- CAN 프레임은 8 바이트, UDS 메시지는 길이가 제각각
- UDS 자체는 메시지를 어떻게 쪼개서 보내는가를 정하지 않음. 메시지 하나를 보낸다 만 알고 있음
- 이런 메시지를 8 바이트 조각으로 나누고, 받는 쪽에서 다시 합치는 일을 하는 것이 ISO-TP(ISO 15765-2)

계층
----------------------------------------------
UDS (ISO 14229-1) - "59 02 FF 21 23 00 AF ..." (19 바이트 메시지 1개)
----------------------------------------------
ISO-TP (ISO 15765-2) - 쪼개기 / 합치기 / 흐름 제어
----------------------------------------------
CAN 프레임 (또는 UART 링크) - ID 0x7E8, 8 바이트 x 여러개
----------------------------------------------

- 이 프로젝트에서는 실제 CAN 대신 UART 위에 CAN 프레임 모양의 링크 프레임을 실어 보낼 것임
- ISO-TP는 아래 계층이 CAN 이든 UART 든 상관하지 않게 만듦

흐름 제어도 필요할까?
- 보내는 쪽이 빠르고 받는 쪽이 느리면, 받는 쪽이 처리하기 전에 다음 조각들이 계속 와서 버퍼가 넘침
- ISO-TP는 받는 쪽이 몇 개씩, 얼마 간격으로 보내라 고 알려주는 Flow Control을 둔다.
- 받는 쪽에 공간이 없다면, 기다려 혹은 너무 커서 못받는 다는 식의 답을 할 수 있음

4가지 프레임
- ISO-TP는 CAN 데이터의 첫 바이트 상위 4비트로 프레임 종류를 구분. 이 부분을 PCI(Protocol Control Information)이라고 함.
  - 0 = SF (길이)
  - 1 = FF (길이 상위 4 비트)
  - 2 = CF (순번(SN))
  - 3 = FC (흐름 상태(FS))

1. Single Frame (SF) : 7 바이트 이하 메시지
- 첫 바이트 하위 4비트가 데이터 길이(1~7)
- 남는 자리는 padding 바이트로 채워서 항상 8 바이트를 보냄.
- ISO 15765-4 (OBD 진단)는 DLC를 8로 고정하도록 요구하고, 많은 OEM이 패딩 값으로 0xCC나 0xAA 를 사용

2. First Frame (FF) : 긴 메시지의 첫 조각
- 첫 바이트 하위 4비트 + 두 번째 바이트 = 전체 메시지 길이 12 비트
- 따라서 클래식 CAN에서 ISO-TP 메시지는 최대 4095 바이트
- 데이터는 6 바이트만 담음 (PCI 가 2 비트를 사용)
- FF를 보낸 쪽은 받는 쪽의 FC를 기다려야 다음 조각을 보낼 수 있음

3. Consecutive Frame (CF) : 나머지 조각들
- 순번 (SN, Sequence Number)이 1부터 시작해서 하나씩 늘어남. 15 다음은 0 (4 비트 이므로)
- 받는 쪽은 SN이 예상과 다르면 조각이 빠졌거나 순서가 꼬인 것으로 보고 수신 중단
- 마지막 CF는 남은 데이터만큼만 채우고 나머지는 padding

4. Flow Control (FC) : 받는 쪽이 보내는 신호
- FS (Flow Status) : 받을 수 있는 상태인가? - 0: CTS (계속 보내) | 1: WAIT (잠깐 기다려) | 2: OVFLW (너무 커서 못 받음)
- BS (Block Size) : CF를 몇 개 보낸 뒤 다시 FC를 기다릴 지 - 0 이면 끝까지 FC 없이 보내도 됨
- STmin (Separation Time) : CF와 CF 사이 최소 간격 - 0x00 ~ 0x7F = 0~127 ms, 0xF1 ~ 0xF9 = 100~900 µs

STmin의 µs 값 : 지금 스케줄러가 ms 단위라 100µs를 정확히 지킬 수 없음. ISO-TP는 최소 간격이라 더 길게 기다리는 건 허용
가능. 따라서 µs 값은 1ms로 올려서 처리할 예정. 정의되지 않은 값(ex. 0x80)은 규격에 따라 가장 긴 값(127 ms)으로 처리됨.


타임아웃
- 조각을 기다리다가 상대가 사라지면 영원히 기다릴 수 없음. ISO-TP는 타임아웃을 정함
- N_Bs : 보내는 쪽이 기다림 | FF(또는 블록 끝) 뒤의 FC | 1000 ms 기본
- N_Cr : 받는 쪽이 기다림 | 다음 CF | 1000 ms 기본
시간이 넘으면 진행 중이던 송신/수신을 버리고 처음 상태로 돌아감


설계 원칙
1. HAL을 모른다. : 프레임 송신은 Callback으로
- HAL을 사용하게 되면 STM32에서만 동작함

2. 시간을 직접 읽지 않음 : now_ms를 인자로 받음
- HAL 사용안해도 가능
- 인자를 받고 바로 실행 가능

3. 메모리를 직접 잡지 않음 : 버퍼는 쓰는 쪽이 제공
- MCU에서는 동적 할당이 단편화와 실패 가능성 때문에 보통 금지
- 버퍼 크기는 쓰는 쪽마다 달라짐
- 버퍼를 밖에서 만들어 포인터와 크기를 넘김

4. 여러개 동시 사용 가능 : 상태를 구조체로 묶음
- ISO-TP는 PC 테스트에서 진단기 쪽과 ECU 쪽을 동시에 만들어 서로 통신하게 함
- 나중에 CAN-FD에서는 채널마다 하나씩 필요
- 상태를 구조체에 담고 모든 함수가 첫 인자로 링크 포인터를 받게 함 (이렇게 하면 링크 여러개 만들기 가능)

5. 범위
- Classic CAN, 8 바이트 프레임
- Normal Addressing (CAN ID로 주소 구분)
- 메시지 최대 4095 바이트
- 링크당 송신 1개, 수신 1개 동시 진행
*/

#ifndef ISOTP_H
#define ISOTP_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Frame format (ISO 15756-2, classic CAN, normal addressing) */
#define ISOTP_CAN_DL 8U /* CAN frame data length */

#define ISOTP_PCI_TYPE_SF 0x0U /* Single Frame      */
#define ISOTP_PCI_TYPE_FF 0x1U /* First Frame       */
#define ISOTP_PCI_TYPE_CF 0x2U /* Consecutive Frame */
#define ISOTP_PCI_TYPE_FC 0x3U /* Flow Control      */

#define ISOTP_SF_MAX_DATA 7U    /* data bytes in SF  */
#define ISOTP_FF_DATA 6U        /* data bytes in FF  */
#define ISOTP_CF_DATA 7U        /* data bytes in CF  */
#define ISOTP_MAX_MSG_LEN 4095U /* 12-bit FF length  */

#define ISOTP_FC_STATUS_CTS 0x0U /* Continue To Send  */
#define ISOTP_FC_STATUS_WAIT 0x1U
#define ISOTP_FC_STATUS_OVFLW 0x2U /* Overflow          */

#define ISOTP_DEFAULT_PADDING 0xCCU
#define ISOTP_DEFAULT_N_BS_MS 1000U
#define ISOTP_DEFAULT_N_CR_MS 1000U

/* Result codes */
typedef enum
{
  ISOTP_OK = 0,         /* success */
  ISOTP_NO_DATA,        /* Receive: no complete message yet - 받을 메시지가 아직 없음 (오류 아님)        */
  ISOTP_BUSY,           /* Send: previous transmission in progress - 이전 송신이 끝나기 전에 또 보내려 함 */
  ISOTP_ERR_PARAM,      /* NULL pointer, zero length, bad config - NULL, 길이 0, 잘못된 설정          */
  ISOTP_ERR_OVERFLOW,   /* message does not fit in the buffer - 메시지가 버퍼보다 큼                   */
  ISOTP_ERR_SEND,       /* send_frame callback reported failure - 송신 콜백이 실패를 알림               */
  ISOTP_ERR_TIMEOUT_BS, /* N_Bs: no Flow Control from receiver - FC를 1초 안에 못 받음                */
  ISOTP_ERR_TIMEOUT_CR, /* N_Cr: no Consecutive Frame from sender - 다음 CF를 1초 안에 못 받음         */
  ISOTP_ERR_WRONG_SN,   /* unexpected Consecutive Frame sequence - CF 순번이 예상과 다름              */
  ISOTP_ERR_INVALID_FS, /* Flow Control with unknown flow status - FC의 FS가 0/1/2 가 아님          */
  ISOTP_ERR_UNEXP_PDU   /* frame type not expected in current state - 지금 상태에서 올 수 없는 프레임   */
} IsoTp_Result;

/*
Lower-layer interface

반환값 bool : 하위 계층이 프레임을 받아들였으면 true, 송신 큐가 가득 찼거나 UART가 실패했으면 false (false 이면 ISO-TP는
ISOTP_ERR_SEND로 처리)

- user_ctx : 쓰는 쪽이 넘겨준 아무 포인터를 그대로 돌려줌 (콜백 안에서 어떤 UART로 보낼지, 테스트에서 어느 기록 배열에
쌓을지 알아야 함)
  - void * : 어떤 타입이든 가리킬 수 있는 포인터. ISO-TP는 이게 무엇을 가리키는지 알 필요도, 알아서도 안됨
- can_id : 이 프레임을 보낼 CAN ID
- data : 8 바이트 프레임 데이터. const: 콜백이 내용을 바꾸면 안됨
- dlc : 데이터 길이. 패딩을 쓰니까 항상 8
*/
typedef bool (*IsoTp_SendFrameFn)(void* user_ctx, uint32_t can_id, const uint8_t* data, uint8_t dlc);

/*
Configuration (set once at init, not changed afterwards)

수신 CAN ID가 없는 이유 : 받은 프레임이 내 것인지 거르는 일은 ISO-TP를 부른 쪽에서 수행
- ISO-TP는 넘겨받은 프레임은 내 것이라고 믿음

block_size, st_min은 우리가 받을 때 값 : 우리가 보낼 때 상대가 보낸 FC의 값을 따라야 함.

필드 순서: 같은 크기끼리 모아서 구조체 중간에 생기는 padding을 줄임.
Cortex-M0+는 정렬되지 않은 접근을 못 해서 컴파일러가 필드 사이에 빈 바이트를 넣는데, 순서를 잘 정하면 RAM이 적게 소모됨
*/
typedef struct
{
  uint32_t tx_can_id;           /* CAN ID used for frames we send - 우리가 보내는 프레임의 CAN ID */
  IsoTp_SendFrameFn send_frame; /* lower-layer transmit function - 송신 함수 */
  void* user_ctx;               /* passed back to send_frame  - 콜백에 돌려줄 포인터 */

  uint8_t block_size; /* BS we advertise in our FC - 우리가 받는 쪽일 때 FC에 쓰는 BS */
  uint8_t st_min;     /* STmin we advertise in our FC - 우리가 받는 쪽일 때 FC에 쓰는 STmin */
  uint8_t padding;    /* filler for unused frame bytes - 빈 바이트 채우는 값 */

  uint32_t n_bs_timeout_ms; /* wait for FC after FF / block - FC 대기 시간 */
  uint32_t n_cr_timeout_ms; /* wait for next CF - CF 대기 시간 */
} IsoTp_Config;

/*
Link State - Allocate by the caller (static or on the stack) / Fields are internal: access only through IsoTp_* function

ISO-TP도 지금 상태에 따라 같은 프레임을 다르게 처리

*/
typedef enum
{
  ISOTP_TX_IDLE = 0,
  ISOTP_TX_WAIT_FC,   /* FF or block sent, waiting for Flow Control */
  ISOTP_TX_SENDING_CF /* sending Consecutive Frames                 */
} IsoTp_TxState;

typedef enum
{
  ISOTP_RX_IDLE = 0,
  ISOTP_RX_WAIT_CF, /* FF received, waiting for Consecutive Frames */
  ISOTP_RX_COMPLETE /* full message in rx_buf, not yet read - 메시지를 다 받았는데 UDS가 아직 읽어 가지 않았을 때, 새
                       메시지가 와서 덮어쓰면 안됨. 읽어 가야 IDLE로 돌아감 */
} IsoTp_RxState;

// 구조체를 헤더에 공개하는 이유는 컴파일러가 IsoTp_Link의 크기를 알아야 함.
// (C에서는 크기를 모르는 타입의 변수를 만들수 없음)
typedef struct
{
  IsoTp_Config config;

  /* Transmit side */
  /* Send()는 FF만 보내고 바로 돌아옴. 나머지 CF는 나중에 Poll()에서 보냄. 그동안 쓰는 쪽이 원래 데이터 배열을 다른
   용도로 쓰거나, 그 배열이 지역 변수라 사라질 수 있음. 그래서 내 버퍼에 복사해두고 거기서 꺼내 보냄 */
  uint8_t* tx_buf;      /* 쓰는 쪽이 준 송신 버퍼, Send() 때 메시지를 여기 복사해 둠 */
  uint16_t tx_buf_size; /* 쓰는 쪽이 준 송신 버퍼, Send() 때 메시지를 여기 복사해 둠 */
  uint16_t tx_len;      /* total message length - 보낼 메시지 전체 길이 */
  uint16_t tx_offset;   /* bytes already sent - 지금까지 보낸 바이트 수 */
  IsoTp_TxState tx_state;
  uint8_t tx_sn;       /* next CF sequence number - 다음 CF에 쓸 순번 */
  uint8_t tx_bs;       /* BS from receiver's FC (0 = no limit) - 상대 FC의 BS와, 이번 블록에서 보낸 CF 수. 같아지면 다시
                          WAIT_FC */
  uint8_t tx_bs_count; /* CFs sent in current block */
  uint8_t tx_st_min_ms; /* STmin from receiver's FC, in ms - 상대 FC의 STmin을 ms로 변환한 값 */
  uint32_t tx_timer_ms; /* time of last relevant event - N_Bs 타임아웃과 STmin 간격을 재는 기준 시각 */

  /* Receive side */
  uint8_t* rx_buf;
  uint16_t rx_buf_size;
  uint16_t rx_len;    /* total message length (from FF) */
  uint16_t rx_offset; /* bytes already received         */
  IsoTp_RxState rx_state;
  uint8_t rx_sn;        /* expected CF sequence number    */
  uint8_t rx_bs_count;  /* CFs received in current block  */
  uint32_t rx_timer_ms; /* time of last received frame    */

  IsoTp_Result last_error;
} IsoTp_Link;

/*
API

ISO-TP의 일은 3가지 사건으로부터 시작
IsoTp_Send() - 위에서 (보낼 메시지)
IsoTp_OnCanFrame() - 아래에서 (받은 프레임)
IsoTp_Poll() - 시간이 흐름 (STmin, 타임아웃)

Poll()이 따로 필요한 이유는
CF는 STmin 간격으로 보내야하고, 타임아웃은 아무 일도 안 일어났을 때 확인해야 함. 따라서 주기적으로 불리는 함수가 빌요.

OnCanFrame()이 void인 이유 : 받은 프레임에서 생긴 문제는 프레임을 넘겨준 쪽(UART)에서 해결할 수 있는 것이 아님.
따라서 반환하지 않고 last_error에 기록.
반면에 Send()의 문제(버퍼 부족, 이미 송신 중)은 부른 쪽(UDS)이 대응해야 해서 결과를 돌려줌

IsoTp_Receive가 복사하는 이유
받은 메시지를 포인터로 빌려주면, UDS가 그걸 쓰는 동안 다음 프레임이 와서 내용이 바뀔 수 있음.
복사해서 주면 UDS는 자기 배열에서 안전하게 처리하고, ISO-TP는 바로 다음 메시지를 받을 수 있음.
*/
/* 쓰는 쪽이 호출 | 시작할 때 한번 | 설정 복사, 버퍼 연결, 상태를 IDLE로 */
IsoTp_Result IsoTp_Init(IsoTp_Link* link, const IsoTp_Config* config, uint8_t* tx_buf, uint16_t tx_buf_size,
                        uint8_t* rx_buf, uint16_t rx_buf_size);

/* 위 계층(UDS)이 호출 | 응답을 보낼 때 | 7바이트 이하면 SF, 아니면 FF를 보내고 WAIT_FC로 */
IsoTp_Result IsoTp_Send(IsoTp_Link* link, const uint8_t* data, uint16_t len, uint32_t now_ms);

/* 아래 계층(UARt)이 호출 | 프레임을 받았을 때마다 | 프레임 종류에 따라 처리 (SF/FF/CF 저장, FC 반영) */
void IsoTp_OnCanFrame(IsoTp_Link* link, const uint8_t* data, uint8_t dlc, uint32_t now_ms);

/* 스케줄러 태스크 | 주기적으로 (예: 1ms, 10ms) | STmin 지나면 다음 CF 송신, 타임아웃 확인 */
void IsoTp_Poll(IsoTp_Link* link, uint32_t now_ms);

/* 위 계층 (UDS) | 주기적으로 | 완성된 메시지가 있으면 out에 복사하고 ISOTP_OK, 없으면 ISOTP_NO_DATA */
IsoTp_Result IsoTp_Receive(IsoTp_Link* link, uint8_t* out, uint16_t out_size, uint16_t* out_len);

/* 위 계층 | 보내기 전 | 이전 송신이 진행 중인지 */
bool IsoTp_IsTxBusy(const IsoTp_Link* link);

/* 디버그 / 테스트 | 필요할 때 | 마지막으로 일어난 오류 (타임아웃 등) */
IsoTp_Result IsoTp_GetLastError(const IsoTp_Link* link);

#ifdef __cplusplus
}
#endif

#endif /* ISOTP_H */