#pragma once
// Minimal stand-in for the application globals, so utils/reedsolomoncoder.cpp builds without the GUI.
#include <QString>
#include <QDebug>
#define errorOut() qDebug()
inline void addToLog(const QString &, int) {}
