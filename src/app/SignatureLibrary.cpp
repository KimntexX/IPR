#include "SignatureLibrary.h"

#include <QDate>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

namespace {
constexpr int FileVersion = 1;
constexpr int SaveDelayMs = 400;
constexpr qsizetype MaximumSignatures = 100;
const QString IdKey = QStringLiteral("id");
}

SignatureLibrary::SignatureLibrary(QString path, QObject *parent)
    : QObject(parent), m_path(std::move(path))
{
    m_saveDelay.setSingleShot(true);
    m_saveDelay.setInterval(SaveDelayMs);
    connect(&m_saveDelay, &QTimer::timeout, this, [this] { save(); });
    load();
}

SignatureLibrary::~SignatureLibrary()
{
    if (m_saveDelay.isActive())
        save();
}

void SignatureLibrary::load()
{
    QFile file(m_path);
    if (m_path.isEmpty() || !file.open(QIODevice::ReadOnly))
        return;   // none saved yet
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    if (root.value(QStringLiteral("version")).toInt() > FileVersion)
        qWarning() << "Signatures written by a newer IPR, read as far as known:" << m_path;
    for (const QJsonValue &value : root.value(QStringLiteral("signatures")).toArray()) {
        const QJsonObject object = value.toObject();
        const QString id = object.value(IdKey).toString();
        if (id.isEmpty() || indexOf(id) >= 0 || m_entries.size() >= MaximumSignatures)
            continue;
        m_entries.append({id, PhotoSignature::fromVariant(object.toVariantMap())});
    }
    m_automatic = root.value(QStringLiteral("automatic")).toBool();
    m_defaultId = root.value(QStringLiteral("default")).toString();
    if (indexOf(m_defaultId) < 0)
        m_defaultId = m_entries.isEmpty() ? QString() : m_entries.first().id;
}

bool SignatureLibrary::save()
{
    m_saveDelay.stop();
    if (m_path.isEmpty())
        return true;
    QJsonArray signatures;
    for (const Entry &entry : std::as_const(m_entries)) {
        QJsonObject object = QJsonObject::fromVariantMap(PhotoSignature::toVariant(entry.style));
        object.insert(IdKey, entry.id);
        signatures.append(object);
    }
    const QJsonObject root{{QStringLiteral("version"), FileVersion},
                           {QStringLiteral("automatic"), m_automatic},
                           {QStringLiteral("default"), m_defaultId},
                           {QStringLiteral("signatures"), signatures}};
    QDir().mkpath(QFileInfo(m_path).absolutePath());
    QSaveFile file(m_path);
    QString error;
    if (!file.open(QIODevice::WriteOnly) || file.write(QJsonDocument(root).toJson()) < 0 || !file.commit())
        error = tr("Les signatures n’ont pas pu être enregistrées : %1").arg(file.errorString());
    if (error != m_saveError) {
        m_saveError = error;
        emit saveErrorChanged();
    }
    return error.isEmpty();
}

void SignatureLibrary::touch()
{
    m_saveDelay.start();
    emit changed();
    emit automaticStyleChanged();
}

int SignatureLibrary::indexOf(const QString &id) const
{
    for (int index = 0; index < m_entries.size(); ++index)
        if (m_entries.at(index).id == id)
            return index;
    return -1;
}

QString SignatureLibrary::uniqueName(const QString &base) const
{
    const auto taken = [this](const QString &name) {
        for (const Entry &entry : m_entries)
            if (entry.style.name == name) return true;
        return false;
    };
    QString name = base;
    for (int number = 2; taken(name); ++number)
        name = QStringLiteral("%1 %2").arg(base).arg(number);
    return name;
}

QVariantList SignatureLibrary::signatures() const
{
    QVariantList list;
    for (const Entry &entry : m_entries) {
        QVariantMap values = PhotoSignature::toVariant(entry.style);
        values.insert(IdKey, entry.id);
        list.append(values);
    }
    return list;
}

void SignatureLibrary::setDefaultId(const QString &id)
{
    if (id == m_defaultId || indexOf(id) < 0)
        return;
    m_defaultId = id;
    touch();
}

void SignatureLibrary::setAutomatic(bool automatic)
{
    if (automatic == m_automatic)
        return;
    m_automatic = automatic;
    touch();
}

QString SignatureLibrary::create()
{
    if (m_entries.size() >= MaximumSignatures)
        return {};
    PhotoSignature::Style style;
    style.name = uniqueName(tr("Signature"));
    style.text = QStringLiteral("© %1").arg(QDate::currentDate().year());
    const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_entries.append({id, style});
    if (m_defaultId.isEmpty())
        m_defaultId = id;
    touch();
    return id;
}

QString SignatureLibrary::duplicate(const QString &id)
{
    const int index = indexOf(id);
    if (index < 0 || m_entries.size() >= MaximumSignatures)
        return {};
    Entry copy = m_entries.at(index);
    copy.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    copy.style.name = uniqueName(tr("%1 (copie)").arg(copy.style.name));
    m_entries.insert(index + 1, copy);
    touch();
    return copy.id;
}

void SignatureLibrary::remove(const QString &id)
{
    const int index = indexOf(id);
    if (index < 0)
        return;
    m_entries.removeAt(index);
    if (m_defaultId == id)
        m_defaultId = m_entries.isEmpty() ? QString() : m_entries.first().id;
    touch();
}

bool SignatureLibrary::update(const QString &id, const QVariantMap &values)
{
    const int index = indexOf(id);
    if (index < 0)
        return false;
    QVariantMap merged = PhotoSignature::toVariant(m_entries.at(index).style);
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        if (merged.contains(it.key()))
            merged.insert(it.key(), it.value());
    const PhotoSignature::Style style = PhotoSignature::fromVariant(merged);
    if (style == m_entries.at(index).style)
        return true;
    m_entries[index].style = style;
    touch();
    return true;
}

QVariantMap SignatureLibrary::signature(const QString &id) const
{
    const int index = indexOf(id);
    if (index < 0)
        return {};
    QVariantMap values = PhotoSignature::toVariant(m_entries.at(index).style);
    values.insert(IdKey, id);
    return values;
}

std::optional<PhotoSignature::Style> SignatureLibrary::automaticStyle() const
{
    const int index = indexOf(m_defaultId);
    if (!m_automatic || index < 0 || !PhotoSignature::drawable(m_entries.at(index).style))
        return std::nullopt;
    return m_entries.at(index).style;
}
