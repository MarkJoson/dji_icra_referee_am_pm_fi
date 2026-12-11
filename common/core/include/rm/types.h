#ifndef RM_TYPES_H
#define RM_TYPES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    RM_OK = 0,
    RM_ERR_PARAM = -1,
    RM_ERR_LEN = -2,
    RM_ERR_CRC = -3,
    RM_ERR_TIMEOUT = -4,
    RM_ERR_NOMEM = -5,
    RM_ERR_STATE = -6,
    RM_ERR_IO = -7,
    RM_ERR_HW = -8,
    RM_ERR_NOT_FOUND = -9,
    RM_ERR_BUSY = -10,
    RM_ERR_OVERFLOW = -11,
    RM_ERR_UNSUPPORTED = -12
} rm_err_t;

#define RM_ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

#if defined(__STDC_VERSION__) && (__STDC_VERSION__ >= 201112L)
#define RM_STATIC_ASSERT(cond, msg) _Static_assert(cond, msg)
#else
#define RM_STATIC_ASSERT(cond, msg) typedef char rm_static_assert_##__LINE__[(cond) ? 1 : -1]
#endif

#ifndef RM_UNUSED
#define RM_UNUSED(x) ((void)(x))
#endif

#ifdef __cplusplus
}
#endif

#endif /* RM_TYPES_H */
