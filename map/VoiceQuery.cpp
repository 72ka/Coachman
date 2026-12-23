// Coachman — Android Auto projection for Sailfish OS
// SPDX-License-Identifier: GPL-3.0-or-later
#include "VoiceQuery.h"

#include "Navigator.h"

#include <QRegularExpression>
#include <QStringList>

namespace {

QString strip(QString text, const QString &pattern) // repeatedly
{
    const QRegularExpression re(pattern, QRegularExpression::CaseInsensitiveOption);
    for (int before = -1; before != text.size();) {
        before = text.size();
        text = text.remove(re).trimmed();
    }
    return text;
}

// For comparing: lower case, letters and digits only.
QString plain(const QString &text)
{
    QString out;
    for (const QChar c : text.toLower()) {
        if (c.isLetterOrNumber())
            out += c;
        else if (c != QLatin1Char('\'') && c != QChar(0x2019) && !out.isEmpty() && !out.endsWith(QLatin1Char(' ')))
            out += QLatin1Char(' ');
    }
    return out.trimmed();
}

int categoryOf(const QString &words)
{
    struct Names
    {
        const char *key, *names;
    };
    static const Names all[] = {
        {"gas", "gas|gas station|gas stations|fuel|fuel station|petrol|petrol station|petrol stations|filling station"},
        {"food", "food|restaurant|restaurants|fast food|something to eat|somewhere to eat|place to eat|places to eat|"
                 "lunch|dinner|breakfast"},
        {"coffee", "coffee|coffee shop|coffee shops|cafe|cafes|caf\u00e9|caf\u00e9s"},
        {"groceries", "groceries|grocery|grocery store|grocery stores|supermarket|supermarkets"},
        {"parking", "parking|parking lot|parking lots|parking garage|car park|place to park|somewhere to park"},
        {"hotels", "hotel|hotels|motel|motels|place to stay|somewhere to stay|place to sleep"},
    };
    for (const Names &n : all) {
        if (!QString::fromUtf8(n.names).split(QLatin1Char('|')).contains(words))
            continue;
        for (int i = 0; i < Navigator::categories().size(); ++i)
            if (QLatin1String(Navigator::categories()[i].key) == QLatin1String(n.key))
                return i;
    }
    return -1;
}

} // namespace

VoiceQuery VoiceQuery::understand(const QString &spoken, const QVariantList &places)
{
    VoiceQuery q;
    // Some recognizers describe what is no speech: "[BLANK_AUDIO]", "(wind blowing)", "*music*".
    QString text = spoken;
    text.remove(QRegularExpression(QStringLiteral("\\[[^\\]]*\\]|\\([^)]*\\)|\\*[^*]*\\*|[\u266a\u266b]")));
    text = text.simplified();
    const auto tidy = [](const QString &s) { return strip(s, QStringLiteral("^[\\s.,;:!?\u2026\"\u201c\u201d-]+|[\\s.,;:!?\u2026\"\u201c\u201d-]+$")); };
    text = tidy(text);
    if (plain(text).isEmpty())
        return q;

    static const QStringList never{QStringLiteral("cancel"), QStringLiteral("never mind"), QStringLiteral("nevermind"),
                                   QStringLiteral("stop"), QStringLiteral("forget it"), QStringLiteral("go back")};
    if (never.contains(plain(text))) {
        q.kind = Kind::Cancel;
        return q;
    }

    // Each only as whole words, and only if something is left.
    const auto cut = [&](const char *pattern) {
        const QString left = tidy(strip(text, QString::fromLatin1(pattern)));
        if (plain(left).size() > 1)
            text = left;
    };
    cut("^(please|okay|ok|hey|um|uh|now|let's|lets|can you|could you|would you|will you|i want to|i wanna|i need to|i'd like to|i would like to)\\b[\\s,]*");
    cut("^(navigate|navigation|directions?|drive|route|get directions|get me directions|give me directions|take me|bring me|get me|go|show me the way|head)( to)?\\s+(?=\\S)");
    cut("^(find me|find|search for|search|look for|look up|looking for|show me|show|where is|where's|where are|i need|i want|get me)\\s+(?=\\S)");
    cut("[\\s,]+(please|thanks|thank you)$");
    cut("[\\s,]+(near me|nearby|near here|close by|around here|around me|close to me|on the way|along the way|along the route|on my way|on my route)$");
    cut("^(the|a|an|some|any)?\\s*(nearest|closest|nearby)\\s+(?=\\S)");

    const QString words = strip(plain(text), QStringLiteral("^(the next|the|a|an|some|any|my|next)\\s+(?=\\S)"));
    q.index = categoryOf(words);
    if (q.index >= 0) {
        q.kind = Kind::Category;
        return q;
    }
    const bool home = words == QLatin1String("home") || words == QLatin1String("house");
    const bool work = words == QLatin1String("work") || words == QLatin1String("office");
    for (int i = 0; i < places.size(); ++i) {
        const QVariantMap place = places[i].toMap();
        const QString kind = place.value(QStringLiteral("kind")).toString();
        if ((home && kind == QLatin1String("home")) || (work && kind == QLatin1String("work"))
            || (kind == QLatin1String("recent") && plain(place.value(QStringLiteral("name")).toString()) == plain(text))) {
            q.kind = Kind::Place;
            q.index = i;
            return q;
        }
    }
    q.kind = home || work ? Kind::Unset : Kind::Search;
    q.text = home ? QStringLiteral("home") : work ? QStringLiteral("work") : text;
    return q;
}
