/**
 * @file    plot_export_layout.h
 * @brief   Lays out the cartesian panels of an SVG plot export: the ranges and ticks of the axes, the legends and the
 *          room each panel takes.
 * @details The layout is worked out before anything is drawn, so the drawing only reads where each part goes.
 */

#ifndef IMCSIM_PLOT_EXPORT_LAYOUT_H
#define IMCSIM_PLOT_EXPORT_LAYOUT_H

#include "plots/plot_export.h"
#include <cstddef>
#include <string>
#include <vector>

namespace GUI {

/**
 * @struct  ValueRange
 * @brief   The lowest and highest value an axis shows.
 */
struct ValueRange {
    double Low = 0.0;
    double High = 1.0;
};

/**
 * @struct  LegendEntry
 * @brief   A legend item and the row it is placed in.
 */
struct LegendEntry {
    const ExportSeries *Series;
    std::size_t Row;
    double Width;
};

/**
 * @struct  YAxisLayout
 * @brief   Range, scale, ticks and tick labels of one Y axis of a panel.
 */
struct YAxisLayout {
    ValueRange Range;
    bool Logarithmic = false;
    std::vector<double> Ticks;
    std::vector<std::string> Labels;
    double LabelWidth = 0.0;
};

/**
 * @struct  PanelLayout
 * @brief   Where a panel is drawn and what its axes and legend hold.
 */
struct PanelLayout {
    double Top = 0.0;
    double HeaderHeight = 0.0;
    double PlotHeight = 0.0;
    std::vector<YAxisLayout> YAxes;
    std::vector<LegendEntry> Legend;
    std::size_t LegendRows = 0;
};

/**
 * @struct  AxisColumns
 * @brief   Horizontal room of the Y axes, shared by every panel so their axes line up.
 */
struct AxisColumns {
    double LeftNameX = 0.0;          ///< Baseline of the name of the left axis, which reads bottom to top.
    std::vector<double> RightWidths; ///< Width of each right axis, from the plot outwards.
};

/**
 * @struct  FigureLayout
 * @brief   Where every panel of a figure goes, and the scale, X range and margins they share.
 */
struct FigureLayout {
    double Scale = 1.0; ///< Size of the image against the 1600x900 design, within MIN_SCALE and MAX_SCALE.
    ValueRange X;       ///< Range of the X axis, which every panel shares.
    std::vector<PanelLayout> Panels;
    AxisColumns Columns;
    double Left = 0.0; ///< Left edge of the plots, past the name and the tick labels of the left axis.
    double PlotWidth = 0.0;
    double PlotHeight = 0.0; ///< Height of the plot of each panel, which the panels share equally.
    double Bottom = 0.0;     ///< Below the X tick labels of the last panel, where the name of the X axis goes.
};

// Axes
double ToAxis(double value, bool logarithmic);
bool IsShownOnAxis(double value, bool logarithmic);

// Ticks
std::vector<double> FindXTicks(ValueRange range, bool logarithmic, double plot_width, double scale);
std::vector<std::string> FormatXTicks(const std::vector<double> &ticks, const ExportFigure &figure);

// Layout
FigureLayout LayOutFigure(const ExportFigure &figure, const ExportStyle &style);

} // namespace GUI

#endif // IMCSIM_PLOT_EXPORT_LAYOUT_H
