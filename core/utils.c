#include "utils.h"

#define MIN_SIZE 64

size_t get_next_size(size_t value) {
  return value < MIN_SIZE ? MIN_SIZE
         : (value > ((SIZE_MAX >> 1) + 1))
             ? SIZE_MAX
             : (size_t)1 << (64 - __builtin_clzll(value - 1));
}
