/**
 * @file    plot_export_csv.cpp
 * @brief   Writes the plots of the export as CSV tables, cartesian figures and Smith charts alike.
 */

#include "plots/plot_export.h"

#include "base/csv_fields.h"
#include <algorithm>
#include <complex>
#include <format>

namespace GUI {

namespace {

std::string CsvHeader(const std::string &name, const std::string &unit) {
    return QuoteCsvField(unit.empty() ? name : std::format("{} ({})", name, unit));
}

/**
 * @brief   The table of a Smith chart: a row per frequency, with the real and imaginary parts of every trace.
 */
std::string RenderSmithCsv(const ExportSmith &smith) {
    std::string text = CsvHeader("Frequency", "Hz");
    for (const ExportSmithTrace &trace : smith.Traces) {
        text += "," + CsvHeader(trace.Name + " real", "") + "," + CsvHeader(trace.Name + " imaginary", "");
    }
    text += "\n";
    const std::size_t rows = smith.Traces.empty() ? 0 : smith.Traces.front().Frequencies.size();
    for (std::size_t row = 0; row < rows; ++row) {
        text += FormatCsvNumber(smith.Traces.front().Frequencies[row]);
        for (const ExportSmithTrace &trace : smith.Traces) {
            const bool has_value = row < trace.Values.size();
            text += "," + (has_value ? FormatCsvNumber(trace.Values[row].real()) : "") + ","
                  + (has_value ? FormatCsvNumber(trace.Values[row].imag()) : "");
        }
        text += "\n";
    }
    return text;
}

/**
 * @brief   A table of numbers, one row per line, with an empty field for a value that is not a number.
 */
std::string RenderTableCsv(const ExportTable &table) {
    std::string text;
    for (std::size_t column = 0; column < table.Columns.size(); ++column) {
        text += (column == 0 ? "" : ",") + QuoteCsvField(table.Columns[column]);
    }
    text += "\n";
    for (const std::vector<double> &row : table.Rows) {
        for (std::size_t column = 0; column < row.size(); ++column) {
            text += (column == 0 ? "" : ",") + FormatCsvNumber(row[column]);
        }
        text += "\n";
    }
    return text;
}

/**
 * @brief   The stability circles under the table of a Smith chart: a row for each, with its place and its stable side.
 */
std::string RenderStabilityCirclesCsv(const ExportSmith &smith) {
    const bool has_stability_circle = std::ranges::any_of(smith.Circles, [](const ExportSmithCircle &circle) {
        return !circle.NoiseFigureDecibels.has_value();
    });
    if (!has_stability_circle) {
        return "";
    }
    std::string text = "\n" + CsvHeader("Stability circle", "") + "," + CsvHeader("Frequency", "Hz") + ","
                     + CsvHeader("Shape", "") + "," + CsvHeader("Center real", "") + ","
                     + CsvHeader("Center imaginary", "") + "," + CsvHeader("Radius", "") + ","
                     + CsvHeader("Stable terminations", "") + "\n";
    for (const ExportSmithCircle &circle : smith.Circles) {
        if (circle.NoiseFigureDecibels) {
            continue;
        }
        const bool has_center = circle.Shape != "none";
        // Adding zero turns a negative zero, which a circle around the origin can hold, into a plain 0
        const std::complex<double> center = circle.Center + std::complex<double>(0.0, 0.0);
        text += QuoteCsvField(circle.Name) + "," + FormatCsvNumber(circle.FrequencyHertz) + "," + circle.Shape + ","
              + (has_center ? FormatCsvNumber(center.real()) : "") + ","
              + (has_center ? FormatCsvNumber(center.imag()) : "") + "," + FormatCsvNumber(circle.Radius) + ","
              + QuoteCsvField(circle.StableRegion) + "\n";
    }
    return text;
}

/**
 * @brief   The noise circles under the table of a Smith chart: a row for each, with its noise figure and its place, and
 *          the optimum source as a point.
 */
std::string RenderNoiseCirclesCsv(const ExportSmith &smith) {
    std::string text;
    for (const ExportSmithCircle &circle : smith.Circles) {
        if (!circle.NoiseFigureDecibels) {
            continue;
        }
        if (text.empty()) {
            text = "\n" + CsvHeader("Noise circle", "") + "," + CsvHeader("Frequency", "Hz") + ","
                 + CsvHeader("Noise figure", "dB") + "," + CsvHeader("Center real", "") + ","
                 + CsvHeader("Center imaginary", "") + "," + CsvHeader("Radius", "") + "\n";
        }
        const std::complex<double> center = circle.Center + std::complex<double>(0.0, 0.0);
        text += QuoteCsvField(circle.Name) + "," + FormatCsvNumber(circle.FrequencyHertz) + ","
              + FormatCsvNumber(*circle.NoiseFigureDecibels) + "," + FormatCsvNumber(center.real()) + ","
              + FormatCsvNumber(center.imag()) + "," + FormatCsvNumber(circle.Radius) + "\n";
    }
    return text;
}

/**
 * @brief   The table of a Polar or Nyquist plot: a row per frequency, with the real and imaginary parts of each trace.
 */
std::string RenderComplexPlaneCsv(const ExportComplexPlane &plane) {
    std::string text = CsvHeader("Frequency", "Hz");
    for (const ExportComplexTrace &trace : plane.Traces) {
        text +=
            "," + CsvHeader(trace.Name + " real", trace.Unit) + "," + CsvHeader(trace.Name + " imaginary", trace.Unit);
    }
    text += "\n";
    const std::size_t rows = plane.Traces.empty() ? 0 : plane.Traces.front().Frequencies.size();
    for (std::size_t row = 0; row < rows; ++row) {
        text += FormatCsvNumber(plane.Traces.front().Frequencies[row]);
        for (const ExportComplexTrace &trace : plane.Traces) {
            const bool has_value = row < trace.Values.size();
            text += "," + (has_value ? FormatCsvNumber(trace.Values[row].real()) : "") + ","
                  + (has_value ? FormatCsvNumber(trace.Values[row].imag()) : "");
        }
        text += "\n";
    }
    return text;
}

/**
 * @brief   The table of a heat map: one column per column value and one row per row value, leaving NaN cells empty.
 */
std::string RenderHeatmapCsv(const ExportHeatmap &heatmap) {
    const std::string row_label =
        heatmap.RowUnit.empty() ? heatmap.RowParameter : std::format("{} ({})", heatmap.RowParameter, heatmap.RowUnit);
    const std::string col_label =
        heatmap.ColUnit.empty() ? heatmap.ColParameter : std::format("{} ({})", heatmap.ColParameter, heatmap.ColUnit);
    std::string text = QuoteCsvField(std::format("{} \\ {}", row_label, col_label));
    for (const double col_value : heatmap.ColValues) {
        text += "," + QuoteCsvField(FormatCsvNumber(col_value));
    }
    text += "\n";
    const std::size_t cols = heatmap.ColValues.size();
    for (std::size_t row = 0; row < heatmap.RowValues.size(); ++row) {
        text += QuoteCsvField(FormatCsvNumber(heatmap.RowValues[row]));
        for (std::size_t col = 0; col < cols; ++col) {
            const std::size_t cell_index = row * cols + col;
            const std::string cell =
                cell_index < heatmap.Cells.size() ? FormatCsvNumber(heatmap.Cells[cell_index]) : "";
            text += "," + cell;
        }
        text += "\n";
    }
    return text;
}

std::string CsvSeriesHeader(const ExportFigure &figure, const ExportPanel &panel, const ExportSeries &series) {
    const std::string name =
        figure.Panels.size() > 1 && !panel.Title.empty() ? std::format("{} {}", panel.Title, series.Name) : series.Name;
    const std::string unit =
        series.TableUnit.value_or(series.Axis < panel.YAxes.size() ? panel.YAxes[series.Axis].Unit : "");
    return CsvHeader(name, unit);
}

struct MultiXCsvColumn {
    std::string Header;
    const std::vector<double> *Values = nullptr;
};

struct MultiXCsvTable {
    std::vector<MultiXCsvColumn> Columns;
    std::size_t MaxRows = 0;
};

MultiXCsvTable CollectMultiXCsvColumns(const ExportFigure &figure) {
    MultiXCsvTable table;
    const std::vector<double> *last_xs = nullptr;
    std::string last_x_name;
    for (const ExportPanel &panel : figure.Panels) {
        for (const ExportSeries &series : panel.Series) {
            if (!series.InTable) {
                continue;
            }
            const std::vector<double> &xs = series.Xs.empty() ? figure.Xs : series.Xs;
            const std::string &x_name = series.XName.empty() ? figure.XAxis.Name : series.XName;
            if (!xs.empty() && (last_xs == nullptr || x_name != last_x_name || xs != *last_xs)) {
                table.Columns.push_back({CsvHeader(x_name, figure.XAxis.Unit), &xs});
                table.MaxRows = std::max(table.MaxRows, xs.size());
                last_xs = &xs;
                last_x_name = x_name;
            }
            const std::vector<double> &samples = series.Samples.empty() ? series.Values : series.Samples;
            table.Columns.push_back({CsvSeriesHeader(figure, panel, series), &samples});
            table.MaxRows = std::max(table.MaxRows, samples.size());
        }
    }
    return table;
}

std::string FormatMultiXCsvTable(const MultiXCsvTable &table) {
    std::string text;
    for (std::size_t col = 0; col < table.Columns.size(); ++col) {
        text += (col == 0 ? "" : ",") + table.Columns[col].Header;
    }
    text += "\n";
    for (std::size_t row = 0; row < table.MaxRows; ++row) {
        for (std::size_t col = 0; col < table.Columns.size(); ++col) {
            if (col > 0) {
                text += ",";
            }
            const std::vector<double> &values = *table.Columns[col].Values;
            if (row < values.size()) {
                text += FormatCsvNumber(values[row]);
            }
        }
        text += "\n";
    }
    return text;
}

/**
 * @brief   Writes a cartesian figure whose series carry per-series X vectors (such as multi-step XY sweeps).
 */
std::string RenderMultiXCsv(const ExportFigure &figure) {
    return FormatMultiXCsvTable(CollectMultiXCsvColumns(figure));
}

} // namespace

/**
 * @brief   Writes the samples of a figure as a CSV table.
 * @param[in] figure    Figure whose X samples and series become the columns; its X range is ignored. A Smith chart
 *                      lists the frequency, then the real and imaginary parts of each trace, and below a blank
 *                      line the stability circles and the noise circles when it has them; one with a table of its
 *                      own, as a load-pull has, lists that table instead.
 * @return  A header row, then one row per X sample: the X value, then each series of each panel in order.
 * @note    Headers carry the unit of their axis, and the panel title when the figure has more than one panel,
 *          since the panels of a Bode plot list the same traces. Missing samples are left empty.
 */
std::string RenderCsv(const ExportFigure &figure) {
    if (figure.Smith && figure.Smith->Table) {
        return RenderTableCsv(*figure.Smith->Table);
    }
    if (figure.Smith) {
        return RenderSmithCsv(*figure.Smith) + RenderStabilityCirclesCsv(*figure.Smith)
             + RenderNoiseCirclesCsv(*figure.Smith);
    }
    if (figure.ComplexPlane) {
        return RenderComplexPlaneCsv(*figure.ComplexPlane);
    }
    if (figure.Heatmap) {
        return RenderHeatmapCsv(*figure.Heatmap);
    }
    const bool has_series_xs = figure.Xs.empty() && std::ranges::any_of(figure.Panels, [](const ExportPanel &panel) {
                                   return std::ranges::any_of(panel.Series, [](const ExportSeries &series) {
                                       return series.InTable && !series.Xs.empty();
                                   });
                               });
    if (has_series_xs) {
        return RenderMultiXCsv(figure);
    }
    std::vector<const ExportSeries *> columns;
    std::string text = CsvHeader(figure.XAxis.Name, figure.XAxis.Unit);
    for (const ExportPanel &panel : figure.Panels) {
        for (const ExportSeries &series : panel.Series) {
            if (!series.InTable) {
                continue;
            }
            text += "," + CsvSeriesHeader(figure, panel, series);
            columns.push_back(&series);
        }
    }
    text += "\n";
    for (std::size_t row = 0; row < figure.Xs.size(); ++row) {
        text += FormatCsvNumber(figure.Xs[row]);
        for (const ExportSeries *series : columns) {
            text += ",";
            const std::vector<double> &samples = series->Samples.empty() ? series->Values : series->Samples;
            if (row < samples.size()) {
                text += FormatCsvNumber(samples[row]);
            }
        }
        text += "\n";
    }
    return text;
}

} // namespace GUI
