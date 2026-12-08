/**
 * @file    check_harmonic_balance.h
 * @brief   Checks the settings and the frequency grid of a harmonic balance before it runs.
 */

#ifndef IMCSIM_CHECK_HARMONIC_BALANCE_H
#define IMCSIM_CHECK_HARMONIC_BALANCE_H

#include "circuit/circuit.h"
#include "simulation/analysis_settings.h"
#include <optional>
#include <string>

namespace Core {

/**
 * @enum    HarmonicDriveKind
 * @brief   How a part drives a harmonic balance.
 */
enum class HarmonicDriveKind {
    NONE,        ///< Not a source, or one that holds still: DC, an AC of zero amplitude or a pulse of equal levels.
    PERIODIC,    ///< A clock, an AC source or a pulse train, which repeats at a frequency of its own.
    UNSUPPORTED, ///< A waveform that harmonic balance cannot represent, such as an exponential or a PWL.
};

/**
 * @struct  HarmonicDrive
 * @brief   Whether a part drives a harmonic balance, and at which frequency.
 */
struct HarmonicDrive {
    HarmonicDriveKind Kind = HarmonicDriveKind::NONE;
    /// Frequency the part repeats at, in hertz, for a periodic drive; 0 for a pulse without a positive period.
    double Frequency = 0.0;
};

std::optional<std::string> CheckHarmonicBalanceSettings(const Circuit &circuit,
                                                        const HarmonicBalanceSettings &settings);
std::optional<std::string> CheckHarmonicBalanceGrid(const HarmonicBalanceSettings &settings);
std::optional<std::string> CheckSecondTone(const HarmonicBalanceTone &tone);
int CountArtificialHarmonics(const HarmonicBalanceSettings &settings);
std::optional<int> FindHarmonicNumber(double frequency, double fundamental);
HarmonicDrive GetHarmonicDrive(const Component &part);

} // namespace Core

#endif // IMCSIM_CHECK_HARMONIC_BALANCE_H
