#ifndef LIS2DH_INIT_H
#define LIS2DH_INIT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int (*lis2dh_reg_write_fn)(const void *context, uint8_t reg,
                                   uint8_t value);
typedef int (*lis2dh_reg_read_fn)(const void *context, uint8_t reg,
                                  uint8_t *value);

int lis2dh_configure_wake_on_motion(const void *context,
                                    lis2dh_reg_write_fn write_reg,
                                    lis2dh_reg_read_fn read_reg);

#ifdef __cplusplus
}
#endif

#endif
