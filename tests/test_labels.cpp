// The names over the things in the dev room (viewer/labels.h).
#include "test_framework.h"

#include "viewer/labels.h"

using namespace iso;

TEST(labels_are_read_and_drawn_a_row_each) {
    std::istringstream in("label 1 2.5 -3 Keypad door\r\nnot one\ntag 0 1 0 Gel\nlabel 1 2\ntag 1 1 1\n");
    const LevelRenderer::Labels all = read_labels(in);
    CHECK(all.each.size() == 2 && all.rows == 2);
    CHECK(all.each[0].at.y == 2.5f && all.each[0].at.z == -3.0f);
    CHECK(all.each[0].share == 1.0f && all.each[1].share < 0.4f);  // (the longest has the whole width)
    CHECK(all.each[0].far > all.each[1].far && all.each[0].high > all.each[1].high);
    CHECK(all.rgba.size() == size_t(all.wide * all.high) * 4);
    const auto ink = [&](int row) { int n = 0; for (int i = all.wide * all.high / 2 * row; i < all.wide * all.high / 2 * (row + 1); i++) n += all.rgba[size_t(i) * 4] == 255; return n; };
    CHECK(ink(0) > ink(1) && ink(1) > 100);
}

TEST(labels_have_every_letter_and_figure) {
    for (const char c : std::string("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-")) CHECK(Hint::letter(c) != Hint::letter(' '));
}

TEST(labels_are_no_more_than_are_drawn) {
    std::string many;
    for (int i = 0; i < 200; i++) many += "tag 0 1 0 Gel\n";
    std::istringstream in(many), none("");
    CHECK(read_labels(in).each.size() == LevelRenderer::kMostLabels);
    CHECK(read_labels(none).each.empty());
}
