#pragma once
#if defined(EDITH_CSV_LOG)
#include <stdint.h>

namespace csv_logger {
void begin();
void tick(uint32_t nowMs);
bool sdReady();
const char *sdFile();
uint32_t rowCount();
} // namespace csv_logger

#endif // EDITH_CSV_LOG
