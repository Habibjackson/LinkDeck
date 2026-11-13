#pragma once
#include <QRegularExpression>
#include <QVariantList>
#include <QVariantMap>
#include <QSet>
#include <algorithm>

namespace linkdeck {
inline QString dialerDigits(QString value)
{
    if (value.size() > 80) return {};
    value.remove(QRegularExpression(QStringLiteral("[\\s().-]")));
    static const QRegularExpression valid(QStringLiteral("^\\+?[0-9]{1,32}$"));
    if (!valid.match(value).hasMatch()) return {};
    if (value.startsWith(QLatin1Char('+'))) value.remove(0, 1);
    return value;
}

// Partial numbers suggest contacts; only a unique full number identifies one.
inline QVariantList dialerSuggestions(const QVariantList &contacts, const QString &input, int limit = 5)
{
    const QString query = dialerDigits(input);
    if (query.size() < 2 || limit < 1 || limit > 10) return {};
    struct Match { QVariantMap contact; int rank; };
    QList<Match> matches;
    for (const auto &value : contacts) {
        const auto contact = value.toMap();
        QSet<QString> seen;
        for (const QString &number : contact.value(QStringLiteral("numbers")).toStringList()) {
            const QString digits = dialerDigits(number);
            if (digits.isEmpty() || seen.contains(digits) || !digits.contains(query)) continue;
            seen.insert(digits);
            auto match = contact;
            match.insert(QStringLiteral("matchedNumber"), number);
            match.insert(QStringLiteral("exactMatch"), digits == query);
            matches.append({match, digits == query ? 0 : digits.startsWith(query) ? 1 : 2});
        }
    }
    std::stable_sort(matches.begin(), matches.end(), [](const Match &a, const Match &b) { return a.rank < b.rank; });
    QVariantList result;
    for (const auto &match : matches) {
        if (result.size() == limit) break;
        result.append(match.contact);
    }
    return result;
}
}
