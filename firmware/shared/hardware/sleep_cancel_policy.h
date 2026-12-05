#pragma once
#include <stdint.h>
#include "../storage/sos_recovery.h"
namespace SleepCancelPolicy {
// Snapshot is already validated/read-back checked by the existing NVS owner.
inline bool matchesPending(const F05Recovery::State& saved, uint32_t event, uint32_t attempts) {
    return event != 0 && attempts <= F05Recovery::kMaxCancelAttempts &&
           saved.activeId == 0 && saved.cancelStatus == F05Recovery::kCancelPending &&
           saved.cancelId == event && saved.cancelAttempts == attempts;
}
inline const char* blockReason(bool identity, bool distress, bool nvsSafe,
                               bool pending, bool durable) {
    if (!identity) return "IDENTITY NOT READY";
    if (distress) return "SOS ACTIVE";
    if (!nvsSafe) return "NVS UNSAFE";
    if (pending && !durable) return "CANCEL NOT SAVED";
    if (pending) return "CANCEL ACK PENDING";
    return nullptr;
}
} // namespace SleepCancelPolicy
