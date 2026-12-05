#include <errno.h>
#include <stddef.h>

#include "lis2dh_init.h"

struct lis2dh_register {
    uint8_t address;
    uint8_t value;
};

int lis2dh_configure_wake_on_motion(const void *context,
                                    lis2dh_reg_write_fn write_reg,
                                    lis2dh_reg_read_fn read_reg)
{
    if (context == NULL || write_reg == NULL || read_reg == NULL) {
        return -EINVAL;
    }

    static const struct lis2dh_register configuration[] = {
        {0x20, 0x57},
        {0x21, 0x09},
        {0x22, 0x40},
        {0x23, 0x88},
        {0x24, 0x08},
        {0x30, 0x2A},
        {0x32, 0x18},
        {0x33, 0x02},
    };
    for (size_t i = 0U; i < sizeof(configuration) / sizeof(configuration[0]);
         i++) {
        int ret = write_reg(context, configuration[i].address,
                            configuration[i].value);
        if (ret != 0) {
            return ret;
        }
    }

    uint8_t source;
    int ret = read_reg(context, 0x26, &source);
    if (ret != 0) {
        return ret;
    }
    return read_reg(context, 0x31, &source);
}
