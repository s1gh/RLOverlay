#pragma once
#include <QString>

namespace AppLog {
QString directory();
void start(const QString &folder, bool verbose);
} // namespace AppLog
