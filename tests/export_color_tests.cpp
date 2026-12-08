/**
 * @file    export_color_tests.cpp
 * @brief   Tests for converting packed ImGui colors to 8-bit sRGB export colors.
 */

#include "base/export_color.h"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("ToExportColor extracts red, green and blue channels and ignores alpha", "[export_color]") {
    const GUI::ExportColor opaque = GUI::ToExportColor(IM_COL32(12, 134, 245, 255));
    CHECK(opaque.Red == 12);
    CHECK(opaque.Green == 134);
    CHECK(opaque.Blue == 245);

    const GUI::ExportColor translucent = GUI::ToExportColor(IM_COL32(12, 134, 245, 0));
    CHECK(translucent.Red == 12);
    CHECK(translucent.Green == 134);
    CHECK(translucent.Blue == 245);

    const GUI::ExportColor partial = GUI::ToExportColor(IM_COL32(0, 255, 128, 90));
    CHECK(partial.Red == 0);
    CHECK(partial.Green == 255);
    CHECK(partial.Blue == 128);
}
