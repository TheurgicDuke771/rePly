#pragma once
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <cmath>

// Fineliner width for written answers, from config.json "ink_thickness":
// 1 thin, 2 medium (default), 3 thick. The Paper Pro stores the same values
// as the stroke thickness of hand-written Fineliner ink.
inline double diaryInkThickness(const QJsonObject &config) {
    const double value=config.value("ink_thickness").toDouble(2.0);
    return std::isfinite(value) ? std::clamp(value,1.0,3.0) : 2.0;
}
inline double diaryInkThickness() {
    QFile file("/home/root/.config/reply/config.json");
    if(!file.open(QIODevice::ReadOnly))return 2.0;
    return diaryInkThickness(QJsonDocument::fromJson(file.readAll()).object());
}
