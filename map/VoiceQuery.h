// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Makes sense of a spoken search: "Take me to the nearest gas station." is the category
// gas, "navigate home" a saved place, and "find Joe Patti's near me" a search for a name.
#pragma once

#include <QString>
#include <QVariantList>

struct VoiceQuery
{
    enum class Kind {
        Nothing,  // no words
        Cancel,
        Category, // index: in Navigator::categories()
        Place,    // index: in the places given
        Unset,    // home or work (text), which has no address yet
        Search,   // text
    };
    Kind kind = Kind::Nothing;
    int index = -1;
    QString text;

    // places: as from Navigator::places()
    static VoiceQuery understand(const QString &spoken, const QVariantList &places);
};
