/**
 * @file    hb_load_pull_measures.cpp
 * @brief   The figures of one load of a load-pull: the impedance of the load, the power it takes, gain and PAE.
 */

#include "analyses/hb/hb_load_pull_measures.h"

#include "analyses/hb/hb_power_measures.h"
#include <cmath>

namespace Nodalys {

namespace {

/// Decibels per decade of a power ratio.
constexpr double POWER_DECIBELS_PER_DECADE = 10.0;
/// What a gain reads when the load takes no power, so a dead output still plots and exports as a number.
constexpr double GAIN_FLOOR_DECIBELS = -300.0;

} // namespace

/**
 * @brief   The impedance of a load from its reflection coefficient, \f$Z_L = Z_0 (1 + \Gamma_L) / (1 - \Gamma_L)\f$.
 * @param[in] reflection      Reflection coefficient of the load, inside the unit circle.
 * @param[in] reference_ohms  Reference impedance the coefficient is against.
 * @return  The impedance in ohms.
 */
std::complex<double> ReflectionToImpedance(const std::complex<double> reflection, const double reference_ohms) {
    return reference_ohms * (1.0 + reflection) / (1.0 - reflection);
}

/**
 * @brief   The admittance of a load from its reflection coefficient, \f$Y_L = (1 - \Gamma_L) / (Z_0 (1 + \Gamma_L))\f$.
 * @param[in] reflection      Reflection coefficient of the load, inside the unit circle.
 * @param[in] reference_ohms  Reference impedance the coefficient is against.
 * @return  The admittance in siemens.
 */
std::complex<double> ReflectionToAdmittance(const std::complex<double> reflection, const double reference_ohms) {
    return (1.0 - reflection) / (reference_ohms * (1.0 + reflection));
}

/**
 * @brief   Works out the figures of one load of a load-pull from the voltage across it.
 * @details The load takes \f$|V_2|^2 \operatorname{Re}(Y_L) / 2\f$ at the fundamental; the input power is the one the
 *          source of port 1 makes available, \f$|a_1|^2 / 2\f$, so the gain is the transducer gain and the efficiency
 *          the one of the power sweep.
 * @param[in] readings  The incident wave, the voltage across the load, its reflection coefficient and the DC power.
 * @return  The load with its impedance, output power, gain, DC power and PAE; the grid position and the iterations are
 *          left at zero for the caller.
 */
LoadPullPoint MeasureLoadPullPoint(const LoadReadings &readings) {
    const double input_watts = readings.Incident * readings.Incident / 2.0;
    const double output_watts = std::norm(readings.LoadVoltage)
                              * ReflectionToAdmittance(readings.LoadReflection, readings.ReferenceOhms).real() / 2.0;
    const bool has_gain = input_watts > 0.0 && output_watts > 0.0;
    return {.Row = 0,
            .Column = 0,
            .LoadReflection = readings.LoadReflection,
            .LoadImpedance = ReflectionToImpedance(readings.LoadReflection, readings.ReferenceOhms),
            .OutputPowerDbm = WattsToDbm(output_watts),
            .GainDecibels =
                has_gain ? POWER_DECIBELS_PER_DECADE * std::log10(output_watts / input_watts) : GAIN_FLOOR_DECIBELS,
            .SupplyPowerWatts = readings.SupplyPowerWatts,
            .PowerAddedEfficiencyPercent =
                ComputePowerAddedEfficiencyPercent(input_watts, output_watts, readings.SupplyPowerWatts),
            .Iterations = 0};
}

} // namespace Nodalys
