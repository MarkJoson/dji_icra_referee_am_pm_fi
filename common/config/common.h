#ifndef RM_CONFIG_COMMON_H
#define RM_CONFIG_COMMON_H

#define RM_FW_VERSION_MAJOR 0
#define RM_FW_VERSION_MINOR 1
#define RM_FW_VERSION_PATCH 0

#define RM_MAX_FRAME_LEN 0x200u
#define RM_MSG_TIMEOUT_MS 2000u

/* Protocol pool object headers observed in the reference modules. */
#define RM_MSG_HEADER_AM_PM 0x2Cu
#define RM_MSG_HEADER_FI 0x1Cu

/* Task/OSAL capacities; concrete module tables override as needed. */
#define RM_MAX_TASKS 10u
#define RM_MAX_TIMERS 20u

#endif /* RM_CONFIG_COMMON_H */
