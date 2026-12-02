#ifndef PARKING_STATUS_H
#define PARKING_STATUS_H
#include "parking_fsm.h"
#include "slot_inputs.h"

/* 供本机 UI/诊断/后续网关读取的数值副本；不包含业务回调指针。
 * 通信时仍须按协议逐字段编码，不能直接发送此结构的原始内存。 */
typedef struct {
    uint32_t sequence, tick, epoch, sensors;
    ParkingState state;
    MotionPhase motion_phase;
    ParkingSlot slots[PARKING_SLOT_COUNT];
    SlotInputsSnapshot inputs;
    uint32_t quote_cents, quote_seconds;
    int32_t position[MOTOR_COUNT];
    MotorFault fault;
    uint8_t selected_slot, pending, reconcile_required, storage_fault, maintenance, upgrading;
    uint8_t quote_uncertain, sms_status, homed[MOTOR_COUNT];
} ParkingStatus;

/* 唯一发布者是 ParkingTask；读取失败表示还未发布，不能视为空闲。 */
void parking_status_publish(const ParkingContext *context, uint32_t now);
uint8_t parking_status_read(ParkingStatus *snapshot);
#endif
