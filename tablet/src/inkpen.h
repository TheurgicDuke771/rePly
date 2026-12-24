#pragma once
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

// Fineliner width for written answers, from config.json "ink_thickness":
// 1 thin (default), 2 medium, 3 thick. The Paper Pro stores the same values
// as the stroke thickness of hand-written Fineliner ink. Thin suits the small
// Kalam answer font; medium makes it look bold.
inline double diaryInkThickness(const QJsonObject &config) {
    const double value=config.value("ink_thickness").toDouble(1.0);
    return std::isfinite(value) ? std::clamp(value,1.0,3.0) : 1.0;
}
inline double diaryInkThickness() {
    QFile file("/home/root/.config/reply/config.json");
    if(!file.open(QIODevice::ReadOnly))return 1.0;
    return diaryInkThickness(QJsonDocument::fromJson(file.readAll()).object());
}
