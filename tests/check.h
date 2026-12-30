#pragma once
#include <QtLogging>

// Keep checks active in release builds too.
#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition))                                                          \
      qFatal("%s:%d: %s", __FILE__, __LINE__, #condition);                     \
  } while (false)
