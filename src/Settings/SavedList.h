#pragma once

#include <algorithm>
#include <concepts>
#include <optional>

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QList>
#include <QtCore/QLoggingCategory>
#include <QtCore/QString>

/// Entries with unique names that a setting stores as a JSON array.
namespace SavedList {

inline constexpr int MAX_NAME_LENGTH = 64;

template <typename T>
concept Entry = requires(const T& entry, const QJsonObject& object) {
    { entry.name } -> std::convertible_to<QString>;
    { entry.toJson() } -> std::same_as<QJsonObject>;
    { T::fromJson(object) } -> std::same_as<std::optional<T>>;
};

[[nodiscard]] inline bool validName(const QString& name)
{
    return !name.isEmpty() && name.size() <= MAX_NAME_LENGTH && std::ranges::none_of(name, [](QChar ch) { return ch.category() == QChar::Other_Control; });
}

/// Adds @a entry or replaces the one with its name. False when a new entry would exceed @a maximum.
template <Entry T>
[[nodiscard]] bool addOrReplace(QList<T>& entries, const T& entry, qsizetype maximum)
{
    const auto existing = std::ranges::find(entries, entry.name, &T::name);
    if (existing != entries.end()) {
        *existing = entry;
    } else if (entries.size() < maximum) {
        entries.append(entry);
    } else {
        return false;
    }
    return true;
}

/// False when no entry is called @a name.
template <Entry T>
[[nodiscard]] bool remove(QList<T>& entries, const QString& name)
{
    return entries.removeIf([&name](const T& entry) { return entry.name == name; }) != 0;
}

/// The valid entries of @a stored, up to @a maximum and the first of each name. Warns in @a category about the rest,
/// calling the entries @a description.
template <Entry T>
[[nodiscard]] QList<T> fromJson(const QString& stored, qsizetype maximum, const QLoggingCategory& category, const char* description)
{
    const QJsonDocument document = QJsonDocument::fromJson(stored.toUtf8());
    const QJsonArray saved = document.array();
    QList<T> entries;
    for (const auto& value : saved) {
        const std::optional<T> entry = T::fromJson(value.toObject());
        if (entry && entries.size() < maximum && std::ranges::find(entries, entry->name, &T::name) == entries.end()) {
            entries.append(*entry);
        }
    }
    // Entries hold passwords or the location of a base station, so the log only counts them.
    if (!stored.isEmpty() && !document.isArray()) {
        qCWarning(category) << "The saved" << description << "are not a JSON array; none are used";
    } else if (entries.size() != saved.size()) {
        qCWarning(category) << "Dropped" << saved.size() - entries.size() << "of" << saved.size() << "saved" << description << "that are not valid, repeat a name or are more than"
                            << maximum;
    }
    return entries;
}

template <Entry T>
[[nodiscard]] QString toJson(const QList<T>& entries)
{
    if (entries.isEmpty()) {
        return {};
    }
    QJsonArray saved;
    for (const T& entry : entries) {
        saved.append(entry.toJson());
    }
    return QString::fromUtf8(QJsonDocument(saved).toJson(QJsonDocument::Compact));
}

}  // namespace SavedList
