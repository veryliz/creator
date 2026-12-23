#pragma once
#include <QtCore>
QString registeredEmail();
void activate(QString email, QString file);
inline bool allowed(int frames) { return frames > 0 && (frames <= 300 || !registeredEmail().isEmpty()); }
