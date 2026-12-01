/**
 * @file    decibels.h
 * @brief   Converts power ratios to decibels and back, and powers in dBm to milliwatts and back.
 */

#ifndef IMCSIM_DECIBELS_H
#define IMCSIM_DECIBELS_H

namespace Core {

double DecibelsFromPowerRatio(double power_ratio);
double PowerRatioFromDecibels(double decibels);

} // namespace Core

#endif // IMCSIM_DECIBELS_H
