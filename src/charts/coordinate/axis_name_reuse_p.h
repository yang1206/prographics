#pragma once
#include "prographics/charts/coordinate/axis_name.h"

namespace ProGraphics {
// 与 AxisName::updateNames / calculateNamePosition 保持一致。只有 X 轴的两个端点使用 gap。
inline bool sameAxisNameLayout(const AxisName::Config& before, const AxisName::Config& after) {
  const auto same = [](const AxisName::NameConfig& a, const AxisName::NameConfig& b) {
    if (a.visible != b.visible) return false;
    return !a.visible || (a.text == b.text && a.unit == b.unit &&
           a.offset == b.offset && a.location == b.location &&
           a.style.fontFamily == b.style.fontFamily && a.style.fontSize == b.style.fontSize &&
           a.style.color == b.style.color && a.style.bold == b.style.bold && a.style.italic == b.style.italic);
  };
  return before.size == after.size && same(before.x, after.x) &&
         (!before.x.visible || before.x.location == AxisName::Location::Middle || before.x.gap == after.x.gap) &&
         same(before.y, after.y) && same(before.z, after.z);
}
} // namespace ProGraphics
