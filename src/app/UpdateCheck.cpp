#include "UpdateCheck.h"

#include "InstalledComponents.h"
#include "UiPreferences.h"

#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>

namespace UpdateCheck {
namespace {

constexpr int Schema = 1;

QUrl secure(const QJsonValue &value)
{
    const QUrl url(value.toString());
    return url.isValid() && url.scheme() == QLatin1String("https") && !url.host().isEmpty() ? url : QUrl();
}

std::nullopt_t fail(QString *error, const QString &reason)
{
    if (error) *error = reason;
    return std::nullopt;
}

}

std::optional<Offer> parse(const QByteArray &json, const QString &channel, QString *error)
{
    QJsonParseError parsing;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parsing);
    if (parsing.error != QJsonParseError::NoError || !document.isObject())
        return fail(error, QStringLiteral("latest.json is not a JSON object"));
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("schema")).toInt() != Schema)
        return fail(error, QStringLiteral("latest.json has an unknown schema"));
    const QJsonObject entry = root.value(QStringLiteral("channels")).toObject().value(channel).toObject();
    const QJsonObject pages = entry.value(QStringLiteral("download_page")).toObject();
    Offer offer{entry.value(QStringLiteral("version")).toString(), secure(entry.value(QStringLiteral("notes_url"))),
                secure(pages.value(QStringLiteral("fr"))), secure(pages.value(QStringLiteral("en")))};
    if (!release(offer.version) || (offer.downloadFrench.isEmpty() && offer.downloadEnglish.isEmpty()))
        return fail(error, QStringLiteral("latest.json has no usable %1 release").arg(channel));
    if (offer.downloadFrench.isEmpty()) offer.downloadFrench = offer.downloadEnglish;
    if (offer.downloadEnglish.isEmpty()) offer.downloadEnglish = offer.downloadFrench;
    return offer;
}

std::optional<QList<int>> release(const QString &label)
{
    static const QRegularExpression pattern(QStringLiteral("^v?(\\d{1,6})\\.(\\d{1,6})\\.(\\d{1,9})(?:-(?:alpha|beta))?(?:\\+[A-Za-z0-9.-]+)?$"));
    const QRegularExpressionMatch found = pattern.match(label.trimmed());
    if (!found.hasMatch())
        return std::nullopt;
    return QList<int>{found.captured(1).toInt(), found.captured(2).toInt(), found.captured(3).toInt()};
}

bool newer(const QString &offered, const QString &running)
{
    const auto a = release(offered);
    const auto b = release(running);
    return a && b && *a > *b;
}

bool due(const QDateTime &last, const QDateTime &now)
{
    return !last.isValid() || last > now || last.secsTo(now) >= 24 * 3600;
}

}

UpdateService::UpdateService(UiPreferences &preferences, const QString &applicationDirectory,
                             const QString &currentVersion, const QUrl &feed, QObject *parent)
    : QObject(parent),
      m_preferences(preferences),
      m_currentVersion(currentVersion),
      m_feed(feed),
      m_installationFolder(InstalledComponents::installationFolder(applicationDirectory)),
      m_maintenanceTool(InstalledComponents::maintenanceTool(m_installationFolder)),
      m_components(InstalledComponents::read(m_installationFolder).value_or(QStringList{}))
{
}

UpdateService::~UpdateService()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
    }
}

bool UpdateService::enabled() const
{
    return m_preferences.value(QStringLiteral("updates/enabled")).toBool();
}

void UpdateService::setEnabled(bool enabled)
{
    const bool changed = enabled != this->enabled() || !asked();
    m_preferences.setValue(QStringLiteral("updates/enabled"), enabled);
    m_preferences.setValue(QStringLiteral("updates/asked"), true);
    if (changed)
        emit stateChanged();
}

bool UpdateService::asked() const
{
    return m_preferences.value(QStringLiteral("updates/asked")).toBool();
}

bool UpdateService::adobeRequested() const
{
    return m_components.contains(QLatin1String(InstalledComponents::Adobe))
        && !m_preferences.value(QStringLiteral("installer/adobeOffered")).toBool();
}

void UpdateService::checkIfDue()
{
    const QDateTime last = QDateTime::fromString(m_preferences.value(QStringLiteral("updates/lastCheck")).toString(),
                                                 Qt::ISODate);
    if (enabled() && UpdateCheck::due(last, QDateTime::currentDateTimeUtc()))
        start(false);
}

void UpdateService::check()
{
    start(true);
}

void UpdateService::start(bool manual)
{
    if (m_reply) {
        m_manual = m_manual || manual;
        return;
    }
    // Once a day at most, even when the site cannot be reached.
    m_preferences.setValue(QStringLiteral("updates/lastCheck"),
                           QDateTime::currentDateTimeUtc().toString(Qt::ISODate));
    if (!m_network)
        m_network = new QNetworkAccessManager(this);
    QNetworkRequest request(m_feed);
    // Nothing that tells who asks: a fixed name, no language, no cookie.
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("IPR"));
    request.setRawHeader("Accept-Language", "*");
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(15000);
    m_manual = manual;
    m_message.clear();
    m_reply = m_network->get(request);
    connect(m_reply, &QNetworkReply::finished, this, &UpdateService::finished);
    emit stateChanged();
}

void UpdateService::finished()
{
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    if (!reply)
        return;
    reply->deleteLater();
    const QByteArray body = reply->error() == QNetworkReply::NoError ? reply->read(UpdateCheck::LargestFeed + 1)
                                                                       : QByteArray();
    QString reason = reply->errorString();
    std::optional<UpdateCheck::Offer> offer;
    if (reply->error() == QNetworkReply::NoError && body.size() <= UpdateCheck::LargestFeed)
        offer = UpdateCheck::parse(body, QStringLiteral("stable"), &reason);
    if (offer) {
        m_offer = *offer;
        m_available = UpdateCheck::newer(m_offer.version, m_currentVersion);
        m_message = m_available ? tr("IPR %1 est disponible ; vous utilisez la version %2.").arg(m_offer.version, m_currentVersion)
                                : tr("IPR est à jour (version %1).").arg(m_currentVersion);
    } else {
        qInfo().noquote() << "Update check failed:" << reason;
        m_message = tr("IPR n’a pas pu vérifier les mises à jour. Vérifiez la connexion à Internet, puis réessayez.");
    }
    const bool manual = m_manual;
    m_manual = false;
    emit stateChanged();
    emit checkFinished(manual);
}

bool UpdateService::install(const QString &language)
{
    if (managed())
        return startMaintenance({QStringLiteral("--start-updater")});
    const QUrl page = language.startsWith(QLatin1String("fr")) ? m_offer.downloadFrench : m_offer.downloadEnglish;
    return !page.isEmpty() && QDesktopServices::openUrl(page);
}

bool UpdateService::manageComponents()
{
    return startMaintenance({QStringLiteral("--start-package-manager")});
}

void UpdateService::dismissAdobe()
{
    m_preferences.setValue(QStringLiteral("installer/adobeOffered"), true);
    emit stateChanged();
}

bool UpdateService::startMaintenance(const QStringList &arguments)
{
    if (m_maintenanceTool.isEmpty() || !QProcess::startDetached(m_maintenanceTool, arguments, m_installationFolder)) {
        m_message = tr("IPR n’a pas pu ouvrir l’outil des composants et mises à jour. Lancez-le depuis le menu Démarrer : « IPR - composants et mises à jour ».");
        emit stateChanged();
        return false;
    }
    emit maintenanceStarted();
    return true;
}
