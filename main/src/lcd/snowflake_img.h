#ifndef SNOWFLAKE_IMG_H
#define SNOWFLAKE_IMG_H

#include <stdint.h>

/* 9x9 六臂线条雪花（带臂尖倒钩），行优先，每行 2 字节，MSB 为最左像素 */
#define SNOWFLAKE_W         9
#define SNOWFLAKE_H         9
#define SNOWFLAKE_ROW_BYTES 2

extern const uint8_t snowflake_bitmap[SNOWFLAKE_H * SNOWFLAKE_ROW_BYTES];

#endif /* SNOWFLAKE_IMG_H */
