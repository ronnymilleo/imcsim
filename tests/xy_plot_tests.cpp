/**
 * @file    xy_plot_tests.cpp
 * @brief   Tests for XY and Lissajous plot option listing, fallback, trace pairing and figure export.
 */

#include "plots/plot_export.h"
#include "plots/xy_plot.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <limits>
#include <string>
#include <vector>

namespace {

using Catch::Matchers::ContainsSubstring;

constexpr GUI::ExportColor COLOR_V1{230, 120, 100};
constexpr GUI::ExportColor COLOR_V2{110, 170, 240};
constexpr GUI::ExportColor COLOR_I1{86, 156, 214};
constexpr GUI::ExportColor COLOR_M1{230, 110, 230};
constexpr GUI::ExportColor COLOR_M2{150, 230, 90};

Core::Transient MakeSampleTransient() {
    Core::Transient transient;
    transient.Times = {0.0, 1e-3, 2e-3, 3e-3};
    transient.NodeVoltages = {
        {0.0, 0.0, 0.0, 0.0},
        {0.0, 1.0, 0.0, -1.0},
        {1.0, 0.0, -1.0, 0.0},
    };
    transient.Currents = {
        {.Name = "R1", .Values = {0.0, 1e-3, 0.0, -1e-3}},
    };
    return transient;
}

Core::DCSweep MakeSteppedDCSweep() {
    Core::DCSweep sweep;
    sweep.SweptSource = "V1";
    sweep.SweptUnit = "V";
    sweep.SweptValues = {0.0, 1.0, 2.0};
    sweep.SteppedSource = "V2";
    sweep.SteppedUnit = "V";

    Core::DCSweepCurve step0;
    step0.StepValue = 0.0;
    step0.NodeVoltages = {{0.0, 0.0, 0.0}, {0.0, 1.0, 2.0}, {0.0, 0.5, 1.0}};
    step0.Currents = {{.Name = "R1", .Values = {0.0, 1e-3, 2e-3}}};

    Core::DCSweepCurve step1;
    step1.StepValue = 5.0;
    step1.NodeVoltages = {{0.0, 0.0, 0.0}, {0.5, 1.5, 2.5}, {0.2, 1.2, 2.2}};
    step1.Currents = {{.Name = "R1", .Values = {0.5e-3, 1.5e-3, 2.5e-3}}};

    sweep.Curves = {step0, step1};
    return sweep;
}

} // namespace

TEST_CASE("X-axis candidate listing includes default axis, measured voltages, currents and math traces", "[xy_plot]") {
    const std::vector<GUI::XYMeasuredNode> nodes = {
        {.Node = 1, .Label = "V(IN)", .Color = COLOR_V1},
        {.Node = 2, .Label = "V(OUT)", .Color = COLOR_V2},
    };
    const std::vector<GUI::XYMeasuredCurrent> currents = {
        {.Name = "R1", .Label = "I(R1)", .Color = COLOR_I1},
    };
    const std::vector<double> math_values = {0.0, 1e-3, 0.0, 1e-3};
    const std::vector<GUI::XYMathTrace> math = {
        {.Label = "M1: V(IN)*I(R1)",
         .Unit = "W",
         .Axis = GUI::XYValueAxis::Y3,
         .Color = COLOR_M1,
         .Values = math_values},
    };

    const std::vector<GUI::XAxisOption> options = GUI::ListXAxisOptions("Time", "s", nodes, currents, math);
    REQUIRE(options.size() == 5);
    CHECK(options[0] == GUI::XAxisOption{.Selection = GUI::DefaultXAxis{}, .Label = "Time", .Unit = "s"});
    CHECK(options[1] == GUI::XAxisOption{.Selection = GUI::NodeVoltageXAxis{1}, .Label = "V(IN)", .Unit = "V"});
    CHECK(options[2] == GUI::XAxisOption{.Selection = GUI::NodeVoltageXAxis{2}, .Label = "V(OUT)", .Unit = "V"});
    CHECK(options[3] == GUI::XAxisOption{.Selection = GUI::ComponentCurrentXAxis{"R1"}, .Label = "I(R1)", .Unit = "A"});
    CHECK(options[4]
          == GUI::XAxisOption{.Selection = GUI::MathChannelXAxis{"M1: V(IN)*I(R1)"},
                              .Label = "M1: V(IN)*I(R1)",
                              .Unit = "W"});
}

TEST_CASE("Stale X-axis selection falls back to the default axis when no longer measured", "[xy_plot]") {
    const std::vector<GUI::XYMeasuredNode> nodes = {
        {.Node = 1, .Label = "V(IN)", .Color = COLOR_V1},
    };
    const std::vector<GUI::XAxisOption> options = GUI::ListXAxisOptions("V1", "V", nodes, {}, {});

    CHECK(GUI::ResolveXAxisSelection(GUI::NodeVoltageXAxis{1}, options)
          == GUI::XAxisSelection{GUI::NodeVoltageXAxis{1}});
    CHECK(GUI::ResolveXAxisSelection(GUI::NodeVoltageXAxis{2}, options) == GUI::XAxisSelection{GUI::DefaultXAxis{}});
    CHECK(GUI::ResolveXAxisSelection(GUI::ComponentCurrentXAxis{"R1"}, options)
          == GUI::XAxisSelection{GUI::DefaultXAxis{}});
    CHECK(GUI::ResolveXAxisSelection(GUI::MathChannelXAxis{"M1: V(IN)*2"}, options)
          == GUI::XAxisSelection{GUI::DefaultXAxis{}});
    CHECK(GUI::IsDefaultXAxis(GUI::DefaultXAxis{}));
    CHECK_FALSE(GUI::IsDefaultXAxis(GUI::NodeVoltageXAxis{1}));
}

TEST_CASE("Transient XY pairing excludes the chosen X trace and assigns Y1, Y2 and Y3 axes", "[xy_plot]") {
    const Core::Transient transient = MakeSampleTransient();
    const std::vector<GUI::XYMeasuredNode> nodes = {
        {.Node = 1, .Label = "V(1)", .Color = COLOR_V1},
        {.Node = 2, .Label = "V(2)", .Color = COLOR_V2},
    };
    const std::vector<GUI::XYMeasuredCurrent> currents = {
        {.Name = "R1", .Label = "I(R1)", .Color = COLOR_I1},
    };
    const std::vector<double> power_values = {0.0, 1e-3, 0.0, 1e-3};
    const std::vector<double> diff_values = {-1.0, 1.0, 1.0, -1.0};
    const std::vector<GUI::XYMathTrace> math = {
        {.Label = "M1: V(1)*I(R1)",
         .Unit = "W",
         .Axis = GUI::XYValueAxis::Y3,
         .Color = COLOR_M1,
         .Values = power_values},
        {.Label = "M2: V(1)-V(2)", .Unit = "V", .Axis = GUI::XYValueAxis::Y1, .Color = COLOR_M2, .Values = diff_values},
    };

    const GUI::XYPlotData data = GUI::BuildXYPlotData(transient, GUI::NodeVoltageXAxis{1}, nodes, currents, math);
    CHECK(data.XAxis.Label == "V(1)");
    CHECK(data.XAxis.Unit == "V");
    CHECK(data.HasY1);
    CHECK(data.HasY2);
    CHECK(data.HasY3);
    CHECK(data.ThirdAxisUnit == "W");
    REQUIRE(data.Series.size() == 4);

    CHECK(data.Series[0].Label == "V(2)");
    CHECK(data.Series[0].Axis == GUI::XYValueAxis::Y1);
    CHECK(data.Series[0].Xs == transient.NodeVoltages[1]);
    CHECK(data.Series[0].Values == transient.NodeVoltages[2]);

    CHECK(data.Series[1].Label == "I(R1)");
    CHECK(data.Series[1].Axis == GUI::XYValueAxis::Y2);
    CHECK(data.Series[1].Dashed);
    CHECK(data.Series[1].Xs == transient.NodeVoltages[1]);
    CHECK(data.Series[1].Values == transient.Currents[0].Values);

    CHECK(data.Series[2].Label == "M1: V(1)*I(R1)");
    CHECK(data.Series[2].Axis == GUI::XYValueAxis::Y3);
    CHECK(data.Series[2].Heavy);
    CHECK(data.Series[2].Values == power_values);

    CHECK(data.Series[3].Label == "M2: V(1)-V(2)");
    CHECK(data.Series[3].Axis == GUI::XYValueAxis::Y1);
    CHECK(data.Series[3].Heavy);
    CHECK(data.Series[3].Values == diff_values);
}

TEST_CASE("Transient XY pairing keeps non-X math channels and omits Y3 when Y3 trace is chosen as X", "[xy_plot]") {
    const Core::Transient transient = MakeSampleTransient();
    const std::vector<GUI::XYMeasuredNode> nodes = {
        {.Node = 1, .Label = "V(1)", .Color = COLOR_V1},
    };
    const std::vector<GUI::XYMeasuredCurrent> currents = {
        {.Name = "R1", .Label = "I(R1)", .Color = COLOR_I1},
    };
    const std::vector<double> power_values = {0.0, 1e-3, 0.0, 1e-3};
    const std::vector<double> diff_values = {-1.0, 1.0, 1.0, -1.0};
    const std::vector<GUI::XYMathTrace> math = {
        {.Label = "M1: V(1)*I(R1)",
         .Unit = "W",
         .Axis = GUI::XYValueAxis::Y3,
         .Color = COLOR_M1,
         .Values = power_values},
        {.Label = "M2: V(1)-V(2)", .Unit = "V", .Axis = GUI::XYValueAxis::Y1, .Color = COLOR_M2, .Values = diff_values},
    };

    const GUI::XYPlotData data =
        GUI::BuildXYPlotData(transient, GUI::MathChannelXAxis{"M1: V(1)*I(R1)"}, nodes, currents, math);
    CHECK(data.XAxis.Label == "M1: V(1)*I(R1)");
    CHECK(data.XAxis.Unit == "W");
    CHECK(data.HasY1);
    CHECK(data.HasY2);
    CHECK_FALSE(data.HasY3);
    CHECK(data.ThirdAxisUnit.empty());
    REQUIRE(data.Series.size() == 3);
    CHECK(data.Series[0].Label == "V(1)");
    CHECK(data.Series[1].Label == "I(R1)");
    CHECK(data.Series[2].Label == "M2: V(1)-V(2)");
    CHECK(data.Series[2].Axis == GUI::XYValueAxis::Y1);
    CHECK(data.Series[2].Xs == power_values);
    CHECK(data.Series[2].Values == diff_values);
}

TEST_CASE("Multi-step DC sweep XY pairing aligns each step's Y curves with that step's X trace", "[xy_plot]") {
    const Core::DCSweep sweep = MakeSteppedDCSweep();
    const std::vector<GUI::XYMeasuredNode> nodes = {
        {.Node = 1, .Label = "V(1)", .Color = COLOR_V1},
        {.Node = 2, .Label = "V(2)", .Color = COLOR_V2},
    };
    const std::vector<GUI::XYMeasuredCurrent> currents = {
        {.Name = "R1", .Label = "I(R1)", .Color = COLOR_I1},
    };

    const GUI::XYPlotData data = GUI::BuildXYPlotData(sweep, GUI::NodeVoltageXAxis{1}, nodes, currents, {});
    CHECK(data.IsStepped);
    CHECK(data.XAxis.Label == "V(1)");
    CHECK(data.XAxis.Unit == "V");
    REQUIRE(data.XRanges.size() == 2);
    REQUIRE(data.Series.size() == 4);

    // Step 0: V2=0V
    CHECK(data.Series[0].Label == "V(2)");
    CHECK(data.Series[0].LegendLabel == "V(2)");
    CHECK(data.Series[0].StepSuffix == " at V2=0V");
    CHECK(data.Series[0].Xs == sweep.Curves[0].NodeVoltages[1]);
    CHECK(data.Series[0].Values == sweep.Curves[0].NodeVoltages[2]);

    CHECK(data.Series[1].Label == "I(R1)");
    CHECK(data.Series[1].LegendLabel == "I(R1)");
    CHECK(data.Series[1].StepSuffix == " at V2=0V");
    CHECK(data.Series[1].Xs == sweep.Curves[0].NodeVoltages[1]);
    CHECK(data.Series[1].Values == sweep.Curves[0].Currents[0].Values);

    // Step 1: V2=5V uses its own X trace and omits duplicate legend entries
    CHECK(data.Series[2].Label == "V(2)");
    CHECK(data.Series[2].LegendLabel.empty());
    CHECK(data.Series[2].StepSuffix == " at V2=5V");
    CHECK(data.Series[2].Xs == sweep.Curves[1].NodeVoltages[1]);
    CHECK(data.Series[2].Values == sweep.Curves[1].NodeVoltages[2]);

    CHECK(data.Series[3].Label == "I(R1)");
    CHECK(data.Series[3].LegendLabel.empty());
    CHECK(data.Series[3].StepSuffix == " at V2=5V");
    CHECK(data.Series[3].Xs == sweep.Curves[1].NodeVoltages[1]);
    CHECK(data.Series[3].Values == sweep.Curves[1].Currents[0].Values);
}

TEST_CASE("XY range listing computes finite min and max bounds for X and every Y trace", "[xy_plot]") {
    Core::Transient transient = MakeSampleTransient();
    const std::vector<GUI::XYMeasuredNode> nodes = {
        {.Node = 1, .Label = "V(1)", .Color = COLOR_V1},
        {.Node = 2, .Label = "V(2)", .Color = COLOR_V2},
    };
    const std::vector<double> math_values = {std::numeric_limits<double>::quiet_NaN(), 2.5, -1.5, 0.5};
    const std::vector<GUI::XYMathTrace> math = {
        {.Label = "M1: ratio", .Unit = "", .Axis = GUI::XYValueAxis::Y3, .Color = COLOR_M1, .Values = math_values},
    };

    const GUI::XYPlotData data = GUI::BuildXYPlotData(transient, GUI::NodeVoltageXAxis{1}, nodes, {}, math);
    const std::vector<GUI::XYTraceRange> ranges = GUI::ListXYTraceRanges(data);
    REQUIRE(ranges.size() == 3);
    CHECK(ranges[0].Label == "V(1)");
    CHECK(ranges[0].Min == -1.0);
    CHECK(ranges[0].Max == 1.0);
    CHECK(ranges[1].Label == "V(2)");
    CHECK(ranges[1].Min == -1.0);
    CHECK(ranges[1].Max == 1.0);
    CHECK(ranges[2].Label == "M1: ratio");
    CHECK(ranges[2].Min == -1.5);
    CHECK(ranges[2].Max == 2.5);
}

TEST_CASE("XY export figure puts the chosen X trace on the X axis and as the first CSV column", "[xy_plot]") {
    const Core::Transient transient = MakeSampleTransient();
    const std::vector<GUI::XYMeasuredNode> nodes = {
        {.Node = 1, .Label = "V(1)", .Color = COLOR_V1},
        {.Node = 2, .Label = "V(2)", .Color = COLOR_V2},
    };
    const std::vector<GUI::XYMeasuredCurrent> currents = {
        {.Name = "R1", .Label = "I(R1)", .Color = COLOR_I1},
    };

    const GUI::XYPlotData data = GUI::BuildXYPlotData(transient, GUI::NodeVoltageXAxis{1}, nodes, currents, {});
    const GUI::ExportFigure figure = GUI::BuildXYExportFigure(data);
    CHECK(figure.XAxis.Name == "V(1)");
    CHECK(figure.XAxis.Unit == "V");
    CHECK(figure.Xs == transient.NodeVoltages[1]);
    REQUIRE(figure.Panels.size() == 1);
    CHECK(figure.Panels[0].YAxes.size() == 2);

    const std::string csv = GUI::RenderCsv(figure);
    CHECK(csv
          == "V(1) (V),V(2) (V),I(R1) (A)\n"
             "0,1,0\n"
             "1,0,0.001\n"
             "0,-1,0\n"
             "-1,0,-0.001\n");

    const auto svg = GUI::RenderSvg(figure, {});
    REQUIRE(svg.has_value());
    CHECK_THAT(*svg, ContainsSubstring(">V(1)</text>"));
    CHECK_THAT(*svg, ContainsSubstring(">V(2)</text>"));
    CHECK_THAT(*svg, ContainsSubstring(">I(R1)</text>"));
}

TEST_CASE("Multi-step DC sweep XY export renders SVG and preserves each step's X column in CSV", "[xy_plot]") {
    const Core::DCSweep sweep = MakeSteppedDCSweep();
    const std::vector<GUI::XYMeasuredNode> nodes = {
        {.Node = 1, .Label = "V(1)", .Color = COLOR_V1},
        {.Node = 2, .Label = "V(2)", .Color = COLOR_V2},
    };
    const std::vector<GUI::XYMeasuredCurrent> currents = {
        {.Name = "R1", .Label = "I(R1)", .Color = COLOR_I1},
    };

    const GUI::XYPlotData data = GUI::BuildXYPlotData(sweep, GUI::NodeVoltageXAxis{1}, nodes, currents, {});
    const GUI::ExportFigure figure = GUI::BuildXYExportFigure(data);
    CHECK(figure.XAxis.Name == "V(1)");
    CHECK(figure.XAxis.Unit == "V");
    CHECK(figure.Xs.empty());

    const std::string csv = GUI::RenderCsv(figure);
    CHECK_THAT(csv,
               ContainsSubstring("V(1) at V2=0V (V),V(2) at V2=0V (V),I(R1) at V2=0V (A),"
                                 "V(1) at V2=5V (V),V(2) at V2=5V (V),I(R1) at V2=5V (A)\n"));
    CHECK_THAT(csv, ContainsSubstring("0,0,0,0.5,0.2,5e-04\n"));
    CHECK_THAT(csv, ContainsSubstring("2,1,0.002,2.5,2.2,0.0025\n"));

    const auto svg = GUI::RenderSvg(figure, {});
    REQUIRE(svg.has_value());
    CHECK_THAT(*svg, ContainsSubstring(">V(1)</text>"));
    CHECK_THAT(*svg, ContainsSubstring(">V(2)</text>"));
    CHECK_THAT(*svg, ContainsSubstring(">I(R1)</text>"));
}
