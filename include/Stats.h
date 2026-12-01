#pragma once
#include <cstddef>

struct Stats{
  size_t count;
  float mean;
  float stdDev;
  float minV;
  float maxV;
};

Stats computeStats(const float *data, size_t n);
