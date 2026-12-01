/**
 * @file    hb_power_measures.h
 * @brief   The figures of a power sweep worked out from its power waves: powers, gain, S21, PAE and 1 dB compression.
 */

#ifndef NODALYS_HB_POWER_MEASURES_H
#define NODALYS_HB_POWER_MEASURES_H

#include "nodalys/results.h"
#include <complex>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Nodalys {

/**
 * @struct  PortWaves
 * @brief   The power waves at the fundamental that one point of a power sweep is measured from, as peak phasors.
 */
struct PortWaves {
    double Incident = 0.0;            ///< \f$a_1\f$, real and positive, as the source of port 1 sets the phase.
    std::complex<double> Transmitted; ///< \f$b_2\f$, the wave leaving port 2 into its reference impedance.
    double SupplyPowerWatts = 0.0;    ///< DC power the independent sources deliver.
    std::optional<double> PreviousPhaseDegrees; ///< Phase of S21 at the point before, to unwrap from, or none.
};

// Power units
[[nodiscard]] double DbmToWatts(double power_dbm);
[[nodiscard]] double WattsToDbm(double power_watts);
[[nodiscard]] double FindIncidentWave(double available_power_watts);

// Sweep
[[nodiscard]] std::expected<std::vector<double>, std::string>
ListSweepPowers(double start_power_dbm, double stop_power_dbm, double step_power_dbm);

// Figures of one point
[[nodiscard]] std::optional<double>
ComputePowerAddedEfficiencyPercent(double input_watts, double output_watts, double supply_watts);
[[nodiscard]] double UnwrapPhaseDegrees(double phase_degrees, double previous_degrees);
[[nodiscard]] PowerSweepPoint MeasurePowerSweepPoint(const PortWaves &waves);

// Compression
[[nodiscard]] std::optional<CompressionPoint> FindOneDecibelCompression(std::span<const PowerSweepPoint> points);
[[nodiscard]] std::vector<std::string>
ListCompressionWarnings(std::span<const PowerSweepPoint> points, bool has_compression, bool is_complete);

} // namespace Nodalys

#endif // NODALYS_HB_POWER_MEASURES_H
