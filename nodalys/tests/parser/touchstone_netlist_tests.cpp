/**
 * @file    touchstone_netlist_tests.cpp
 * @brief   Tests for the Nodalys Touchstone v1 parser, S-parameter block netlist elements, and CLI file resolution.
 */

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <nodalys/nodalys.h>

#include "cli/cli.h"
#include "parser/syntax/touchstone_parser.h"

#include <cmath>
#include <complex>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <numbers>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace {

constexpr double COMPLEX_TOLERANCE = 1e-12;

std::complex<double> PolarDegrees(const double magnitude, const double degrees) {
    return std::polar(magnitude, degrees * std::numbers::pi / 180.0);
}

void CheckComplexClose(const std::complex<double> actual, const std::complex<double> expected, const double tolerance) {
    CHECK_THAT(actual.real(), WithinAbs(expected.real(), tolerance));
    CHECK_THAT(actual.imag(), WithinAbs(expected.imag(), tolerance));
}

/**
 * @class   TempTestDirectory
 * @brief   Temporary directory isolated to one test case and removed on destruction.
 */
class TempTestDirectory {
public:
    TempTestDirectory() {
        std::random_device seed;
        m_Path = std::filesystem::temp_directory_path() / std::format("nodalys-touchstone-{:08x}", seed());
        std::filesystem::create_directories(m_Path);
    }

    ~TempTestDirectory() {
        std::error_code ignored;
        std::filesystem::remove_all(m_Path, ignored);
    }

    TempTestDirectory(const TempTestDirectory &) = delete;
    TempTestDirectory &operator=(const TempTestDirectory &) = delete;

    const std::filesystem::path &Path() const { return m_Path; }

    void WriteFile(const std::filesystem::path &relative, const std::string_view contents) const {
        const std::filesystem::path target = m_Path / relative;
        std::filesystem::create_directories(target.parent_path());
        REQUIRE(Nodalys::SaveStringToFile(target.string(), contents));
    }

private:
    std::filesystem::path m_Path;
};

int RunCliInProcess(const std::vector<std::string> &arguments,
                    const std::string &standard_input_text,
                    std::string &standard_output_text,
                    std::string &standard_error_text) {
    std::vector<const char *> argv{"nodalys"};
    for (const std::string &arg : arguments) {
        argv.push_back(arg.c_str());
    }
    std::istringstream input_stream(standard_input_text);
    std::ostringstream output_stream;
    std::ostringstream error_stream;
    const int code =
        Nodalys::RunCli(static_cast<int>(argv.size()), argv.data(), input_stream, output_stream, error_stream);
    standard_output_text = output_stream.str();
    standard_error_text = error_stream.str();
    return code;
}

} // namespace

TEST_CASE("GetTouchstoneFilePortCount reads port counts from .sNp extensions", "[nodalys][touchstone]") {
    CHECK(Nodalys::GetTouchstoneFilePortCount("load.s1p") == 1);
    CHECK(Nodalys::GetTouchstoneFilePortCount("filter.s2p") == 2);
    CHECK(Nodalys::GetTouchstoneFilePortCount("/data/dir.v1/COUPLER.S4P") == 4);
    CHECK(Nodalys::GetTouchstoneFilePortCount("matrix.s12p") == 12);

    CHECK_FALSE(Nodalys::GetTouchstoneFilePortCount("filter.csv").has_value());
    CHECK_FALSE(Nodalys::GetTouchstoneFilePortCount("filter.sp").has_value());
    CHECK_FALSE(Nodalys::GetTouchstoneFilePortCount("filter.s0p").has_value());
    CHECK_FALSE(Nodalys::GetTouchstoneFilePortCount("s2p").has_value());
    CHECK_FALSE(Nodalys::GetTouchstoneFilePortCount("dir.s2p/noext").has_value());
}

TEST_CASE("ParseTouchstone reads 1-port, 2-port, and N-port Touchstone v1 files", "[nodalys][touchstone]") {
    SECTION("1-port MA with MHz and custom reference impedance") {
        const std::string text = "! One-port load\n"
                                 "# MHz S MA R 75\n"
                                 "100 0.5 -90 ! inline comment\n"
                                 "200 0.25 45\n";
        const auto parsed = Nodalys::ParseTouchstone(text, 1);
        REQUIRE(parsed.has_value());
        CHECK(parsed->ReferenceOhms == 75.0);
        REQUIRE(parsed->Points.size() == 2);
        CHECK_THAT(parsed->Points[0].FrequencyHz, WithinRel(100e6, 1e-12));
        CHECK_THAT(parsed->Points[1].FrequencyHz, WithinRel(200e6, 1e-12));
        CheckComplexClose(parsed->Points[0].Matrix[0], PolarDegrees(0.5, -90.0), COMPLEX_TOLERANCE);
        CheckComplexClose(parsed->Points[1].Matrix[0], PolarDegrees(0.25, 45.0), COMPLEX_TOLERANCE);
    }

    SECTION("2-port maps S11 S21 S12 S22 into row-major order") {
        const std::string text = "# Hz S RI R 50\n"
                                 "1e6 0.11 0.01 0.21 0.02 0.12 0.03 0.22 0.04\n";
        const auto parsed = Nodalys::ParseTouchstone(text, 2);
        REQUIRE(parsed.has_value());
        REQUIRE(parsed->Points.size() == 1);
        const auto &m = parsed->Points[0].Matrix;
        REQUIRE(m.size() == 4);
        CHECK(m[0] == std::complex<double>(0.11, 0.01)); // S11
        CHECK(m[1] == std::complex<double>(0.12, 0.03)); // S12
        CHECK(m[2] == std::complex<double>(0.21, 0.02)); // S21
        CHECK(m[3] == std::complex<double>(0.22, 0.04)); // S22
    }

    SECTION("3-port DB and kHz across continuation lines") {
        const std::string text = "# khz s db r 50\n"
                                 "10 -20 0 -6.020599913 180 -40 90\n"
                                 "   -6.020599913 180 -20 0 -40 0\n"
                                 "   -40 -90 -40 0 -20 0\n";
        const auto parsed = Nodalys::ParseTouchstone(text, 3);
        REQUIRE(parsed.has_value());
        REQUIRE(parsed->Points.size() == 1);
        CHECK_THAT(parsed->Points[0].FrequencyHz, WithinRel(10e3, 1e-12));
        const auto &m = parsed->Points[0].Matrix;
        REQUIRE(m.size() == 9);
        CheckComplexClose(m[0], {0.1, 0.0}, 1e-9);   // S11
        CheckComplexClose(m[1], {-0.5, 0.0}, 1e-9);  // S12
        CheckComplexClose(m[2], {0.0, 0.01}, 1e-9);  // S13
        CheckComplexClose(m[3], {-0.5, 0.0}, 1e-9);  // S21
        CheckComplexClose(m[6], {0.0, -0.01}, 1e-9); // S31
    }

    SECTION("Default option line and only first option line honored") {
        const auto bare_option = Nodalys::ParseTouchstone("#\n2 0.5 0\n", 1);
        REQUIRE(bare_option.has_value());
        CHECK(bare_option->ReferenceOhms == 50.0);
        CHECK_THAT(bare_option->Points[0].FrequencyHz, WithinRel(2e9, 1e-12));
        CheckComplexClose(bare_option->Points[0].Matrix[0], {0.5, 0.0}, COMPLEX_TOLERANCE);

        const auto no_option = Nodalys::ParseTouchstone("1.5 +0.25 0\n", 1);
        REQUIRE(no_option.has_value());
        CHECK(no_option->ReferenceOhms == 50.0);
        CHECK_THAT(no_option->Points[0].FrequencyHz, WithinRel(1.5e9, 1e-12));

        const auto two_options = Nodalys::ParseTouchstone("# Hz S RI R 50\n# GHz S MA R 75\n1 0.1 0.2\n", 1);
        REQUIRE(two_options.has_value());
        CHECK(two_options->ReferenceOhms == 50.0);
        CHECK(two_options->Points[0].FrequencyHz == 1.0);
    }

    SECTION("Trailing Touchstone v1 noise block in .s2p is ignored") {
        const std::string text = "# GHz S MA R 50\n"
                                 "1.0 0.1 0 0.9 -10 0.9 -10 0.1 0\n"
                                 "2.0 0.2 0 0.8 -20 0.8 -20 0.2 0\n"
                                 "! trailing noise parameters\n"
                                 "1.0 0.5 0.3 45 0.2\n"
                                 "2.0 0.6 0.3 50 0.2\n";
        const auto parsed = Nodalys::ParseTouchstone(text, 2);
        REQUIRE(parsed.has_value());
        REQUIRE(parsed->Points.size() == 2);
        CHECK_THAT(parsed->Points[0].FrequencyHz, WithinRel(1e9, 1e-12));
        CHECK_THAT(parsed->Points[1].FrequencyHz, WithinRel(2e9, 1e-12));
    }
}

TEST_CASE("ParseTouchstone rejects invalid Touchstone files with clear errors", "[nodalys][touchstone]") {
    SECTION("Non-S parameters") {
        for (const std::string_view type : {"Y", "Z", "G", "H"}) {
            const auto res = Nodalys::ParseTouchstone(std::format("# GHz {} RI R 50\n1 0.1 0\n", type), 1);
            REQUIRE_FALSE(res.has_value());
            CHECK_THAT(res.error(), ContainsSubstring(std::format("{}-parameters", type)));
        }
    }

    SECTION("Touchstone 2.0 bracketed keywords") {
        const auto res = Nodalys::ParseTouchstone("[Version] 2.0\n# GHz S MA R 50\n1 0.1 0\n", 1);
        REQUIRE_FALSE(res.has_value());
        CHECK_THAT(res.error(), ContainsSubstring("Touchstone 2.0"));
    }

    SECTION("Decreasing or duplicate frequencies inside the S-parameter table") {
        const auto s1p_dec = Nodalys::ParseTouchstone("# GHz S RI R 50\n2 0.1 0\n1 0.2 0\n", 1);
        REQUIRE_FALSE(s1p_dec.has_value());
        CHECK_THAT(s1p_dec.error(), ContainsSubstring("frequencies do not increase"));

        const auto s2p_dec = Nodalys::ParseTouchstone("# GHz S RI R 50\n"
                                                      "2 0.1 0 0.8 0 0.8 0 0.1 0\n"
                                                      "1 0.2 0 0.7 0 0.7 0 0.2 0\n",
                                                      2);
        REQUIRE_FALSE(s2p_dec.has_value());
        CHECK_THAT(s2p_dec.error(), ContainsSubstring("frequencies do not increase"));

        const auto s2p_dup = Nodalys::ParseTouchstone("# GHz S RI R 50\n"
                                                      "1 0.1 0 0.8 0 0.8 0 0.1 0\n"
                                                      "1 0.2 0 0.7 0 0.7 0 0.2 0\n",
                                                      2);
        REQUIRE_FALSE(s2p_dup.has_value());
        CHECK_THAT(s2p_dup.error(), ContainsSubstring("frequencies do not increase"));
    }

    SECTION("Negative frequency, invalid R, truncated point, non-numeric word, and empty file") {
        CHECK_FALSE(Nodalys::ParseTouchstone("# GHz S RI R 50\n-1 0.1 0\n", 1).has_value());
        CHECK_FALSE(Nodalys::ParseTouchstone("# GHz S RI R 0\n1 0.1 0\n", 1).has_value());
        CHECK_FALSE(Nodalys::ParseTouchstone("# GHz S RI R -50\n1 0.1 0\n", 1).has_value());
        CHECK_FALSE(Nodalys::ParseTouchstone("# GHz S RI R\n1 0.1 0\n", 1).has_value());
        CHECK_FALSE(Nodalys::ParseTouchstone("# GHz S RI R 50\n1 0.1 0 0.8 0\n", 2).has_value());
        CHECK_FALSE(Nodalys::ParseTouchstone("# GHz S RI R 50\n1 0.1 bad\n", 1).has_value());
        CHECK_FALSE(Nodalys::ParseTouchstone("! empty\n# GHz S RI R 50\n", 1).has_value());
        CHECK_FALSE(Nodalys::ParseTouchstone("# GHz S RI R 50\n1 0.1 0\n", 0).has_value());
    }
}

TEST_CASE("Netlist parser reads Touchstone S-parameter blocks and keeps S switches working",
          "[nodalys][parser][touchstone]") {
    const TempTestDirectory dir;
    // 1-port 150-ohm resistor load in a 50-ohm system: Gamma = (150 - 50) / (150 + 50) = 0.5
    dir.WriteFile("load.s1p", "# Hz S RI R 50\n1e6 0.5 0\n1e9 0.5 0\n");
    // 2-port 6 dB matched attenuator (S11 = S22 = 0, S21 = S12 = 0.5)
    dir.WriteFile("sub dir/atten.s2p", "# MHz S MA R 50\n1 0 0 0.5 0 0.5 0 0 0\n100 0 0 0.5 0 0.5 0 0 0\n");

    SECTION("1-port Touchstone block with S1 name and relative path") {
        const std::string netlist = "* 1-port Touchstone\n"
                                    "P1 in 0 portnum=1 z0=50\n"
                                    "S1 in 0 FILE=load.s1p\n"
                                    ".sp lin 2 1e6 1e9\n"
                                    ".end\n";
        const auto parsed = Nodalys::ParseNetlist(netlist, dir.Path());
        REQUIRE(parsed.has_value());
        const auto sp = Nodalys::ComputeSParameters(parsed->CircuitInstance,
                                                    std::get<Nodalys::SParameterConfig>(parsed->Analyses[0].Config));
        REQUIRE(sp.has_value());
        CheckComplexClose(sp->Get(0, 1, 1), {0.5, 0.0}, 1e-9);
        CheckComplexClose(sp->Get(1, 1, 1), {0.5, 0.0}, 1e-9);
    }

    SECTION("2-port Touchstone block with SNP name, quoted path with spaces, and lowercase file=") {
        const std::string netlist = "* 2-port Touchstone\n"
                                    "P1 in 0 portnum=1 z0=50\n"
                                    "P2 out 0 portnum=2 z0=50\n"
                                    "SNP1 in out 0 file=\"sub dir/atten.s2p\"\n"
                                    ".sp lin 2 1e6 1e8\n"
                                    ".end\n";
        const auto parsed = Nodalys::ParseNetlist(netlist, dir.Path());
        REQUIRE(parsed.has_value());
        const auto sp = Nodalys::ComputeSParameters(parsed->CircuitInstance,
                                                    std::get<Nodalys::SParameterConfig>(parsed->Analyses[0].Config));
        REQUIRE(sp.has_value());
        CheckComplexClose(sp->Get(0, 1, 1), {0.0, 0.0}, 1e-9);
        CheckComplexClose(sp->Get(0, 2, 1), {0.5, 0.0}, 1e-9);
        CheckComplexClose(sp->Get(0, 1, 2), {0.5, 0.0}, 1e-9);
        CheckComplexClose(sp->Get(0, 2, 2), {0.0, 0.0}, 1e-9);
    }

    SECTION("Single-quoted FILE= path and spaced assignment") {
        const std::string netlist = "* Single quoted\n"
                                    "P1 in 0 portnum=1 z0=50\n"
                                    "Sload in 0 FILE = 'load.s1p'\n"
                                    ".sp lin 1 1e6 1e6\n"
                                    ".end\n";
        const auto parsed = Nodalys::ParseNetlist(netlist, dir.Path());
        REQUIRE(parsed.has_value());
        const auto sp = Nodalys::ComputeSParameters(parsed->CircuitInstance,
                                                    std::get<Nodalys::SParameterConfig>(parsed->Analyses[0].Config));
        REQUIRE(sp.has_value());
        CheckComplexClose(sp->Get(0, 1, 1), {0.5, 0.0}, 1e-9);
    }

    SECTION("Voltage-controlled switch S line without FILE= still works") {
        const std::string netlist = "* Switch\n"
                                    "V1 1 0 5\n"
                                    "Vctrl 3 0 5\n"
                                    "S1 1 2 3 0 SWMOD\n"
                                    "Rload 2 0 1k\n"
                                    ".model SWMOD SW(VT=2.5 VH=0.1 RON=1 ROFF=1G)\n"
                                    ".op\n"
                                    ".end\n";
        const auto parsed = Nodalys::ParseNetlist(netlist);
        REQUIRE(parsed.has_value());
        const auto op = Nodalys::ComputeOperatingPoint(parsed->CircuitInstance);
        REQUIRE(op.has_value());
        CHECK_THAT(op->NodeVoltages[2], WithinRel(5.0 * 1000.0 / 1001.0, 1e-6));
    }

    SECTION("Invalid Touchstone block lines in netlists are rejected") {
        const auto fail = [&](const std::string_view element_line) {
            return Nodalys::ParseNetlist(std::format("* bad\n{}\n.op\n.end\n", element_line), dir.Path());
        };
        CHECK_FALSE(fail("S1 in 0 FILE=missing.s1p").has_value());
        CHECK_FALSE(fail("S1 in 0 FILE=load.s2p").has_value());
        CHECK_FALSE(fail("SNP1 in out 0 FILE=load.s1p").has_value());
        CHECK_FALSE(fail("S1 in 0 FILE=sub dir/atten.s2p").has_value());
        CHECK_FALSE(fail("S1 in 0 FILE=bad.txt").has_value());
        CHECK_FALSE(fail("S1 in 0 FILE=\"\"").has_value());
        CHECK_FALSE(fail("S1 0 FILE=load.s1p").has_value());
        CHECK_FALSE(fail("S1 in 0 FILE=load.s1p extra").has_value());
    }
}

TEST_CASE("Nodalys CLI resolves relative FILE= paths and exports two-port noise parameters",
          "[nodalys][cli][touchstone][noise]") {
    const TempTestDirectory dir;
    dir.WriteFile("data/atten.s2p", "# MHz S MA R 50\n1 0 0 0.5 0 0.5 0 0 0\n10 0 0 0.5 0 0.5 0 0 0\n");

    const std::filesystem::path netlist_path = dir.Path() / "circuit.cir";
    const std::filesystem::path csv_path = dir.Path() / "out.csv";
    const std::filesystem::path json_path = dir.Path() / "out.json";

    const std::string netlist = "* Touchstone CLI\n"
                                ".temp 16.85\n"
                                "P1 in 0 portnum=1 z0=50\n"
                                "P2 out 0 portnum=2 z0=50\n"
                                "SNP1 in out 0 FILE=data/atten.s2p\n"
                                ".sp lin 2 1e6 1e7\n"
                                ".end\n";
    REQUIRE(Nodalys::SaveStringToFile(netlist_path.string(), netlist));

    std::string stdout_text;
    std::string stderr_text;
    REQUIRE(RunCliInProcess({"-b", "-f", "csv", "-o", csv_path.string(), netlist_path.string()},
                            "",
                            stdout_text,
                            stderr_text)
            == EXIT_SUCCESS);
    REQUIRE(RunCliInProcess({"-b", "-f", "json", "-o", json_path.string(), netlist_path.string()},
                            "",
                            stdout_text,
                            stderr_text)
            == EXIT_SUCCESS);

    auto read_file = [](const std::filesystem::path &p) {
        std::ifstream file(p);
        std::ostringstream ss;
        ss << file.rdbuf();
        return ss.str();
    };

    const std::string csv = read_file(csv_path);
    CHECK_THAT(csv, ContainsSubstring(",NF_dB,Fmin_dB,Rn_Ohm,GammaOpt_re,GammaOpt_im\n"));
    CHECK_THAT(csv, ContainsSubstring("1000000,"));
    // Matched 6.0206 dB attenuator at 290 K has NF = Fmin = 6.0206 dB
    CHECK_THAT(csv, ContainsSubstring("6.0205999,6.0205999"));

    const std::string json = read_file(json_path);
    CHECK_THAT(json, ContainsSubstring("\"noise_parameters\": ["));
    CHECK_THAT(json, ContainsSubstring("\"nf_db\": 6.0205999"));
    CHECK_THAT(json, ContainsSubstring("\"fmin_db\": 6.0205999"));
    CHECK_THAT(json, ContainsSubstring("\"rn_ohms\":"));
    CHECK_THAT(json, ContainsSubstring("\"gamma_opt\": {\"re\":"));
}
