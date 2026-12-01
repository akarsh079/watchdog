#include "Stats.h"
#include <Arduino.h>

Stats computeStats(const float *data, size_t n){
  if (n == 0){
    return Stats{};
  }
  if(n == 1){
    return Stats{n, data[0], 0, data[0], data[0]};
  }

  float minValue = data[0];
  float maxValue = data[0];
  double totalSum = 0;
  for(size_t i = 0; i < n; ++i){
    if(data[i] < minValue){
      minValue = data[i];
    }
    if(data[i] > maxValue){
      maxValue = data[i];
    }
    totalSum += static_cast<double>(data[i]);
  }
  double meanValue = totalSum / n;

  double sumOfDiff = 0;
  for(size_t j = 0; j < n; ++j){
    double diff = static_cast<double>(data[j]) - meanValue;
    sumOfDiff += (diff * diff);
  }
  double stdDeviValue = sqrt((sumOfDiff / (n - 1)));
  return Stats{n, static_cast<float>(meanValue), static_cast<float>(stdDeviValue), minValue, maxValue};
}

