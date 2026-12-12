#include "digital_zoom_132/zoom.h"
#include "iq4/display_mask.hpp"
#include "manual_white_balance_84/conversion.h"
#include "melody_99/score.h"
#include "perspective_90/geometry.h"
#include <cassert>
#include <cmath>
#include <cstdio>

static void white_balance() {
    for (int kelvin : {2500, 5500, 10000}) {
        for (int tint : {-300, 0, 300}) {
            Iq4ManualWbValues84 value{kelvin, tint};
            assert(iq4_manual_wb_values_valid_84(&value));
        }
    }
    for (auto value : {Iq4ManualWbValues84{2501, 0}, {5500, 301}, {10010, 0}}) {
        assert(!iq4_manual_wb_values_valid_84(&value));
    }
    Iq4ManualWbRgb84 gains{};
    assert(iq4_manual_wb_rgb_from_coordinates_84(.2f, .3f, &gains) == IQ4_MANUAL_WB_OK84);
    assert(gains.r == 1 && std::abs(gains.g - 2.5f) < .00001 && std::abs(gains.b - 1.5f) < .00001);
    std::printf(R"("white_balance":{"kelvin":[%d,%d,%d],"tint_tenths":[%d,%d,1],"test_rb":[0.2,0.3],"gains":[%.7g,%.7g,%.7g]})",
                IQ4_MANUAL_WB_MIN_K84, IQ4_MANUAL_WB_MAX_K84, IQ4_MANUAL_WB_K_STEP84,
                IQ4_MANUAL_WB_MIN_TINT84, IQ4_MANUAL_WB_MAX_TINT84, gains.r, gains.g, gains.b);
}

static void guides() {
    std::printf(R"(,"zoom_frames":[)");
    Iq4ZoomRect132 frame{};
    assert(!iq4_digital_zoom_frame_132(2, 640, 480, &frame));
    for (unsigned mode = 0; mode < IQ4_ZOOM_COUNT132; ++mode) {
        assert(iq4_digital_zoom_frame_132(mode, 14204, 10652, &frame));
        assert(!(frame.x % 2 || frame.y % 2) && frame.w + 2 * frame.x == 14204 && frame.h + 2 * frame.y == 10652);
        std::printf("%s[%d,%d,%d,%d]", mode ? "," : "", frame.x, frame.y, frame.w, frame.h);
    }
    std::printf(R"(],"guides":{)");
    for (int pitch : {-10, 0, 10}) {
        Pc90Plan guide{};
        assert(pc90_plan_oriented(0, pitch, 80, 53.4f, 40, &guide));
        std::printf(R"(%s"%d":[)", pitch == -10 ? "" : ",", pitch);
        for (unsigned corner = 0; corner < 4; ++corner) {
            auto point = guide.point[corner];
            assert(point.x >= 0 && point.x <= 1 && point.y >= 0 && point.y <= 1);
            std::printf("%s[%.7g,%.7g]", corner ? "," : "", point.x, point.y);
        }
        std::printf("]");
    }
    std::printf(R"(},"display_masks":[)");
    iq4::display::ViewMapping mapping{{0,0,640,480},{0,0,640,480},{},true,false};
    iq4::display::TemporaryMask mask;
    for (auto mode : {iq4::MaskMode::XPan65_24, iq4::MaskMode::Ratio16_9, iq4::MaskMode::Ratio3_2, iq4::MaskMode::Ratio1_1}) {
        mask.select(mode);
        auto plan = mask.plan(mapping);
        assert(plan.hasCommands() && plan.fills.size() == 2);
        auto area = plan.sourceFrame;
        assert(std::abs(2 * area.x + area.width - 640) < 1e-6 && std::abs(2 * area.y + area.height - 480) < 1e-6);
        std::printf("%s[%.7g,%.7g,%.7g,%.7g]",mode == iq4::MaskMode::XPan65_24 ? "" : ",",area.x,area.y,area.width,area.height);
    }
    mapping.fullSourceMappingKnown = false;
    assert(!mask.plan(mapping).hasCommands());
    mapping.fullSourceMappingKnown = true;
    mask.exitToFactory();
    assert(!mask.plan(mapping).hasCommands());
    std::printf("]");
}

static void melodies() {
    const char *names[] = {"Two Tigers", "Ode to Joy", "Fur Elise"};
    std::printf(R"(,"melodies":[)");
    for (unsigned song = 0; song < 3; ++song) {
        const auto *score = iq4_melody_score_99(song);
        assert(score && score->notes && score->count);
        std::printf(R"(%s{"name":"%s","notes":[)", song ? "," : "", names[song]);
        for (unsigned index = 0; index < score->count; ++index) {
            auto note = score->notes[index];
            assert(note.milliseconds > 0);
            std::printf("%s[%d,%d]",index ? "," : "", note.pitch, note.milliseconds);
        }
        std::printf("]}");
    }
    assert(!iq4_melody_score_99(3));
    std::printf("]");
}

int main() {
    std::printf("{");
    white_balance();
    guides();
    melodies();
    std::puts("}");
}
