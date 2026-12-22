// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Finds an Android app's launcher entry, which Sailfish's Android AppSupport
// writes when the app is installed, and starts it from there.
#pragma once

#include <QString>
#include <QStringList>

struct AndroidApp
{
    QString name;
    QString exec; // empty: not installed

    bool installed() const { return !exec.isEmpty(); }
    bool start() const;

    static QStringList launcherDirs();
    static AndroidApp find(const QString &package, const QStringList &dirs = launcherDirs());
};
