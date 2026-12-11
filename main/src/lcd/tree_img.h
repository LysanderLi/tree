#ifndef TREE_IMG_H
#define TREE_IMG_H

#include <stdint.h>

/* 80x120 圣诞树：顶星 + 四层带装饰点树冠 + 树干/底座 + 周围雪花点。
 * 行优先，每行 10 字节，MSB 为最左像素。 */
#define TREE_IMG_WIDTH     80
#define TREE_IMG_HEIGHT    120
#define TREE_IMG_ROW_BYTES ((TREE_IMG_WIDTH + 7) / 8)

extern const uint8_t tree_img_bitmap[TREE_IMG_HEIGHT * TREE_IMG_ROW_BYTES];

#endif /* TREE_IMG_H */
