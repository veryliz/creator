#pragma once
#include "project.h"

inline constexpr int freeExportSeconds = 30;
QString registeredEmail();
void activate(QString email, QString file);
inline bool allowed(int frames) {
    return frames > 0 && (frames <= freeExportSeconds * fps || !registeredEmail().isEmpty());
}
