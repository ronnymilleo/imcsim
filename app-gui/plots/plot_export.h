/**
 * @file    plot_export.h
 * @brief   Renders plots described as data into SVG images and CSV tables for reports.
 * @details The Output window describes what it plots as an ExportFigure; this file draws it again on its own, so
 *          the image does not depend on the screen, its size or its theme.
 */

#ifndef IMCSIM_PLOT_EXPORT_H
#define IMCSIM_PLOT_EXPORT_H

#include "base/svg_writer.h"
#include "plots/complex_plane.h"
#include <complex>
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace GUI {

/**
 * @struct  ExportRange
 * @brief   The part of an axis that the image shows.
 */
struct ExportRange {
    double From = 0.0;
    double To = 0.0;
};

/**
 * @struct  ExportTick
 * @brief   A tick of an axis with a name in place of its value, such as a lane of logic signals.
 */
struct ExportTick {
    double Value = 0.0;
    std::string Label;
};

/**
 * @struct  ExportAxis
 * @brief   Name and unit of an axis, and how its ticks are written.
 * @details With prefixes, ticks read like the values the user types followed by the unit ("10ms", "1kHz");
 *          decibels and degrees read better as plain numbers, so their unit is left to the name. A logarithmic Y
 *          axis, as for noise densities, has its ticks at decades and leaves out values that are not positive; the X
 *          axis takes its scale from the figure instead. An axis may also hold named ticks and a fixed range, as the
 *          lanes of logic signals do.
 */
struct ExportAxis {
    std::string Name;
    std::string Unit;
    bool UsesPrefixes = true;
    bool Logarithmic = false;
    /// Empty: round ticks across the range of the samples, or decades on a logarithmic axis.
    std::vector<ExportTick> Ticks;
    std::optional<ExportRange> Range; ///< Empty: the range of the samples, with some room.
};

/**
 * @struct  ExportSeries
 * @brief   One trace of a panel, sampled at the X values of its figure.
 */
struct ExportSeries {
    std::string Name;        ///< Heads its CSV column, with the unit of its axis.
    std::string LegendLabel; ///< Empty: no legend entry, as for the second and later curves of a DC sweep family.
    std::vector<double> Values;
    /// Empty: the CSV lists the values. Otherwise it lists these, for values that only stand for something, such as
    /// the heights of a logic signal in its lane standing for its voltages.
    std::vector<double> Samples;
    std::size_t Axis = 0; ///< Index in the Y axes of the panel.
    ExportColor Color;
    bool Dashed = false;
    bool Heavy = false;
    /// Whether the CSV lists it; false for a line that only helps draw another, as the bottom edge of a bus lane.
    bool InTable = true;
    /// The unit its CSV column names in place of the one of its axis, as for the values of a bus, which are numbers.
    std::optional<std::string> TableUnit;
    std::vector<double> Xs; ///< Per-series X samples when series do not share figure.Xs, as in multi-step XY sweeps.
    std::string XName;      ///< CSV header name for Xs when Xs is set; defaults to figure.XAxis.Name when empty.
};

/**
 * @struct  ExportNote
 * @brief   A short text placed at a point of a panel, such as the stepped value of a DC sweep curve.
 */
struct ExportNote {
    double X = 0.0;
    double Y = 0.0;
    std::size_t Axis = 0;
    std::string Text;
    bool Centered = false; ///< Centered on its point instead of beside it, as the bit labels of a logic lane are.
};

/**
 * @struct  ExportPanel
 * @brief   One set of axes with its traces; the first Y axis is on the left and any others on the right.
 */
struct ExportPanel {
    std::string Title;
    std::vector<ExportAxis> YAxes;
    std::vector<ExportSeries> Series;
    std::vector<ExportNote> Notes;
};

/**
 * @struct  ExportSmithTrace
 * @brief   One curve of a Smith chart: a reflection coefficient at every frequency of a sweep.
 */
struct ExportSmithTrace {
    std::string Name; ///< Names the curve in the legend and heads its CSV columns, such as "S11".
    ExportColor Color;
    std::vector<double> Frequencies;
    /// The reflection coefficient at each frequency, as real and imaginary parts.
    std::vector<std::complex<double>> Values;
};

/**
 * @struct  ExportSmithStroke
 * @brief   A straight stroke of the hatching of a region of the Smith chart, between two points of the plane.
 */
struct ExportSmithStroke {
    std::complex<double> From;
    std::complex<double> To;
};

/**
 * @struct  ExportSmithCircle
 * @brief   A stability circle of a two-port on a Smith chart, with the hatching of the side that is unstable, or a
 *          circle of constant noise figure.
 * @details One that does not cross the chart has no boundary and no hatching and is not drawn, but its row stays in the
 *          CSV table, saying that the whole chart is stable or unstable. The noise circles are listed in a table of
 *          their own, with the optimum source as a point of radius 0.
 */
struct ExportSmithCircle {
    std::string Name; ///< Names it in the legend and in the CSV table, such as "Source stability circle".
    ExportColor Color;
    double FrequencyHertz = 0.0;
    std::string Shape;           ///< "circle", "line", "point" or "none".
    std::complex<double> Center; ///< The center of a circle, or the point of a line nearest to the origin.
    double Radius = 0.0;         ///< Not a number for a line and for none.
    std::string StableRegion;    ///< Which terminations are stable, in words, for the CSV table.
    /// The part of the boundary inside the chart and a margin: a run of points per piece.
    std::vector<std::vector<std::complex<double>>> Boundary;
    std::vector<ExportSmithStroke> Hatch;
    /// The noise figure every source on the circle gives, for a noise circle; none for a stability circle.
    std::optional<double> NoiseFigureDecibels;
};

/**
 * @struct  ExportSmithContour
 * @brief   A contour of constant value over the Smith chart, such as the output power of a load-pull, in runs of
 * points.
 */
struct ExportSmithContour {
    std::string Name; ///< Names it in the legend, such as "Pout 27.5 dBm".
    ExportColor Color;
    bool Dashed = false;
    std::vector<std::vector<std::complex<double>>> Pieces; ///< One run of points of the plane per piece.
};

/**
 * @struct  ExportSmithMarker
 * @brief   A point of the Smith chart marked with a dot, such as the optimum load of a load-pull.
 */
struct ExportSmithMarker {
    std::string Name; ///< Names it in the legend.
    ExportColor Color;
    std::complex<double> Point;
};

/**
 * @struct  ExportTable
 * @brief   A table of numbers for the CSV of a chart whose rows are not the samples of a sweep, such as the loads of a
 *          load-pull.
 */
struct ExportTable {
    std::vector<std::string> Columns; ///< The header of each column, with its unit.
    /// The rows, each with one value per column; a value that is not a number leaves its field empty.
    std::vector<std::vector<double>> Rows;
};

/**
 * @struct  ExportSmith
 * @brief   A Smith chart: its curves on the plane of the reflection coefficient, with the grid of normalized
 *          resistance and reactance, and the stability circles of a two-port when it has them, or the contours, the
 *          marked points and the table of a load-pull.
 */
struct ExportSmith {
    std::string Title;
    std::vector<ExportSmithTrace> Traces;
    std::vector<ExportSmithCircle> Circles;
    std::vector<ExportSmithContour> Contours;
    std::vector<ExportSmithMarker> Markers;
    std::optional<ExportTable> Table; ///< The CSV lists it in place of the traces when it is set.
};

/**
 * @struct  ExportComplexTrace
 * @brief   One complex-valued frequency locus on a Polar or Nyquist plot.
 */
struct ExportComplexTrace {
    std::string Name;        ///< Heads its CSV real/imaginary columns.
    std::string LegendLabel; ///< Empty: omitted from the legend, as for non-selected parameter steps.
    std::string Unit;        ///< Unit appended to CSV column headers when non-empty.
    ExportColor Color;
    bool Dashed = false;
    bool Faint = false; ///< Drawn lighter in the background, as for stepped parameter runs.
    std::vector<double> Frequencies;
    std::vector<std::complex<double>> Values;
};

/**
 * @struct  ExportComplexPlane
 * @brief   A Polar or Nyquist diagram in the complex plane, with equal real and imaginary scales.
 */
struct ExportComplexPlane {
    std::string Title;
    ComplexPlaneKind Kind = ComplexPlaneKind::POLAR;
    bool MirrorNegativeFrequencies = false; ///< Draws the conjugate negative-frequency locus on Nyquist plots.
    std::optional<std::complex<double>> CriticalPoint; ///< Marked on Nyquist plots (typically `-1 + j0`).
    std::vector<ExportComplexTrace> Traces;
};

/**
 * @struct  ExportHeatmap
 * @brief   A two-dimensional scalar heat map on row and column axes with a Viridis color scale.
 */
struct ExportHeatmap {
    std::string Title;
    std::string ColParameter;
    std::string ColUnit;
    std::vector<double> ColValues;
    std::string RowParameter;
    std::string RowUnit;
    std::vector<double> RowValues;
    std::string ValueLabel; ///< Such as "Gain (dB)" or "Phase (deg)".
    std::string ValueUnit;  ///< Such as "dB" or "deg".
    /// RowValues.size() rows of ColValues.size() values, row-major; NaN renders as missing/empty.
    std::vector<double> Cells;
};

/**
 * @struct  ExportFigure
 * @brief   Panels stacked top to bottom that share one X axis and its samples.
 */
struct ExportFigure {
    ExportAxis XAxis;
    bool XLogarithmic = false;
    std::vector<double> Xs;
    std::optional<ExportRange> XRange; ///< Empty: the whole X data.
    std::vector<ExportPanel> Panels;
    /// A Smith chart in place of the panels: when set, only it is drawn, and its CSV lists the real and imaginary
    /// parts, then the stability circles.
    std::optional<ExportSmith> Smith;
    /// A Polar or Nyquist plot in place of the panels: when set, renders on equal complex-plane axes and exports
    /// real and imaginary columns to CSV.
    std::optional<ExportComplexPlane> ComplexPlane;
    /// A heat map in place of the panels: when set, renders the colored cell grid and scale bar, and exports a 2-D
    /// CSV table.
    std::optional<ExportHeatmap> Heatmap;
};

/**
 * @struct  ExportStyle
 * @brief   Image size in pixels and theme: light for print, or the dark look of the application.
 */
struct ExportStyle {
    int Width = 1600;
    int Height = 900;
    bool Dark = false;
};

constexpr int MIN_EXPORT_SIZE = 200;
constexpr int MAX_EXPORT_SIZE = 8192;

// Rendering
std::expected<std::string, std::string> RenderSvg(const ExportFigure &figure, const ExportStyle &style);
std::string RenderCsv(const ExportFigure &figure);

} // namespace GUI

#endif // IMCSIM_PLOT_EXPORT_H
