#include "instance_table.h"

// Pinned by name in src/engine/hot_data.ld (checked by tools/hot_data.py)
uint8_t engine_instance_table[ENGINE_INSTANCE_TABLE_BYTES] __attribute__((aligned(16)));
