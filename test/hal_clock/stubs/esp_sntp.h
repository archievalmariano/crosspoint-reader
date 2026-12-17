#pragma once
enum { SNTP_SYNC_STATUS_RESET = 0, SNTP_SYNC_STATUS_COMPLETED = 1 };
inline int sntp_get_sync_status() { return SNTP_SYNC_STATUS_RESET; }
