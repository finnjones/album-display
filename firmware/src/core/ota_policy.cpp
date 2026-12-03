#include "core/ota_policy.h"

OtaAction otaDecide(bool pending, bool ready, uint32_t uptimeMs) {
  if (!pending) return OtaAction::None;
  if (ready) return OtaAction::MarkValid;
  return uptimeMs >= kOtaRollbackAfterMs ? OtaAction::Rollback : OtaAction::None;
}
