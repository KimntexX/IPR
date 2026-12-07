#include "RemoteSources.h"

#include "CredentialStore.h"
#include "ImageListModel.h"
#include "IprProtocol.h"
#include "RemoteCache.h"
#include "RemoteClient.h"
#include "RemoteService.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <limits>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QSettings>
#include <QSet>

#include <algorithm>
#include <utility>

namespace {

constexpr qint64 defaultCacheBytes = 2LL * 1024 * 1024 * 1024;
constexpr int maximumPages = 2000;

struct Account {
    RemoteService::Definition service;
    qint64 id;
    QString name;
    QByteArray token;
    bool persisted;
};

QString keyOf(const Account &account)
{
    return RemoteService::accountKey(account.service, account.id);
}

QString safeLabel(const QString &label, const QByteArray &token)
{
    auto result = label;
    if (!token.isEmpty())
        result.replace(QString::fromLatin1(token), QStringLiteral("••••"));
    return result;
}

} // namespace

class RemoteSources::Worker : public QObject {
public:
    Worker(RemoteSources &owner, const QString &cacheRoot, QString settingsFile,
           CredentialStore::Vault storage, int loopbackTimeout)
        : cache(cacheRoot, defaultCacheBytes), ui(owner), settingsFile(std::move(settingsFile)),
          vault(std::move(storage)), loopbackTimeout(loopbackTimeout)
    {
    }

    void start()
    {
        client = loopbackTimeout > 0 ? new RemoteClient(RemoteClient::LoopbackForTests{loopbackTimeout}, this)
                                     : new RemoteClient(this);
        QSettings settings(settingsFile, QSettings::IniFormat);
        const auto entries = QJsonDocument::fromJson(settings.value(QStringLiteral("accounts")).toByteArray()).array();
        for (const auto &value : entries) {
            const auto row = value.toObject();
            auto definition = RemoteService::parse(QJsonDocument(row).toJson());
            if (!definition && loopbackTimeout > 0)
                definition = RemoteService::loopbackForTests(row.value(QStringLiteral("base_url")).toString());
            const auto id = row.value(QStringLiteral("user_id")).toInteger();
            if (definition && id > 0) {
                Account account{*definition, id, row.value(QStringLiteral("user_name")).toString(),
                                {}, row.value(QStringLiteral("persisted")).toBool()};
                accounts.insert(keyOf(account), account);
            }
        }
        publishAccounts();
    }

    void publishAccounts()
    {
        QVariantList rows;
        for (const auto &entry : std::as_const(accounts)) {
            rows.append(QVariantMap{{QStringLiteral("key"), keyOf(entry)},
                                    {QStringLiteral("name"), entry.name},
                                    {QStringLiteral("server"), entry.service.name},
                                    {QStringLiteral("temporary"), !entry.persisted}});
        }
        post([rows](RemoteSources &owner) {
            owner.m_accounts = rows;
            emit owner.accountsChanged();
        });
    }

    void saveAccounts()
    {
        QJsonArray rows;
        for (const auto &entry : std::as_const(accounts)) {
            rows.append(QJsonObject{
                {QStringLiteral("id"), entry.service.id}, {QStringLiteral("name"), entry.service.name},
                {QStringLiteral("protocol"), QStringLiteral("ipr-v1")},
                {QStringLiteral("auth"), QStringLiteral("token")},
                {QStringLiteral("base_url"), entry.service.base.toString(QUrl::FullyEncoded)},
                {QStringLiteral("user_id"), entry.id}, {QStringLiteral("user_name"), entry.name},
                {QStringLiteral("persisted"), entry.persisted}});
        }
        QSettings settings(settingsFile, QSettings::IniFormat);
        settings.setValue(QStringLiteral("accounts"), QJsonDocument(rows).toJson(QJsonDocument::Compact));
    }

    void connectAccount(RemoteService::Definition service, QByteArray token, quint64 generation)
    {
        stop(generation);
        client->configure(service.base, token);
        client->get(service.base, [this, service, token, generation](RemoteClient::Result result) {
            if (generation != revision)
                return;
            if (!result) {
                report(result.error);
                return;
            }
            const auto session = IprProtocol::readSession(result.data);
            if (!session) {
                report(result.data.value(QStringLiteral("api_version")).isDouble()
                           && result.data.value(QStringLiteral("api_version")).toInteger() != 1
                           ? QStringLiteral("version") : QStringLiteral("response"));
                return;
            }
            if (!session->scopes.contains(QStringLiteral("read"))) {
                report(QStringLiteral("insufficient_scope"));
                return;
            }
            Account entry{service, session->userId, safeLabel(session->userName, token), token, false};
            const auto key = keyOf(entry);
            postCurrent([key](RemoteSources &owner) {
                owner.m_account = key;
                emit owner.accountChanged();
            });
            entry.persisted = vault.write(key, token);
            if (!entry.persisted && accounts.value(key).persisted)
                vault.remove(key);
            accounts.insert(key, entry);
            saveAccounts();
            publishAccounts();
            accountKey = key;
            base = entry.service.base;
            online = true;
            pageSize = std::min<qsizetype>(200, session->pageMax);
            refreshFolders();
        });
    }

    void selectAccount(const QString &key, quint64 generation)
    {
        stop(generation);
        auto it = accounts.find(key);
        if (it == accounts.end())
            return;
        accountKey = key;
        auto &entry = it.value();
        if (entry.token.isEmpty() && entry.persisted)
            entry.token = vault.read(key);
        base = entry.service.base;
        if (!RemoteService::validToken(QString::fromLatin1(entry.token))) {
            publishFolders(savedObject(QStringLiteral("folders")));
            report(QStringLiteral("needs_token"));
            return;
        }
        client->configure(base, entry.token);
        client->get(base, [this, generation](RemoteClient::Result result) {
            if (generation != revision)
                return;
            const auto session = IprProtocol::readSession(result.data);
            if (!result || !session) {
                publishFolders(savedObject(QStringLiteral("folders")));
                report(!result ? result.error : QStringLiteral("version"));
                return;
            }
            if (session->userId != accounts.value(accountKey).id) {
                publishFolders(savedObject(QStringLiteral("folders")));
                report(QStringLiteral("invalid_token"));
                return;
            }
            if (!session->scopes.contains(QStringLiteral("read"))) {
                report(QStringLiteral("insufficient_scope"));
                return;
            }
            pageSize = std::min<qsizetype>(200, session->pageMax);
            online = true;
            refreshFolders();
        });
    }

    void refreshFolders()
    {
        const auto generation = revision;
        client->get(base.resolved(QUrl(QStringLiteral("folders/"))),
                    [this, generation](RemoteClient::Result result) {
            if (generation != revision)
                return;
            if (!result || !publishFolders(result.data)) {
                publishFolders(savedObject(QStringLiteral("folders")));
                report(!result ? result.error : QStringLiteral("response"));
                return;
            }
            saveObject(QStringLiteral("folders"), result.data);
            report({});
        });
    }

    void removeAccount(const QString &key, quint64 generation)
    {
        if (accountKey == key)
            stop(generation);
        const auto entry = accounts.value(key);
        if (entry.persisted && !vault.remove(key)) {
            report(QStringLiteral("vault_remove"));
            return;
        }
        accounts.remove(key);
        QSettings settings(settingsFile, QSettings::IniFormat);
        settings.remove(QStringLiteral("sources/") + key);
        saveAccounts();
        publishAccounts();
    }

    void selectFolder(const QUuid &id, quint64 generation)
    {
        revision = generation;
        client->cancelAll();
        original.clear();
        folder = id;
        photos.clear();
        requested.clear();
        pages = QJsonArray{};
        snapshotBytes = 0;
        const auto snapshot = savedObject(folderKey());
        if (!online) {
            appendSaved(snapshot);
            return;
        }
        readPage(IprProtocol::folderPhotos(base, id, pageSize), snapshot);
    }

    void readPage(const QUrl &url, const QJsonObject &snapshot)
    {
        if (requested.contains(url) || requested.size() >= maximumPages) {
            report(QStringLiteral("response"));
            return;
        }
        requested.insert(url);
        const auto generation = revision;
        client->get(url, [this, generation, snapshot](RemoteClient::Result result) {
            if (generation != revision)
                return;
            const auto page = IprProtocol::readPage(result.data, base, folder);
            if (!result || !page) {
                if (requested.size() == 1)
                    appendSaved(snapshot);
                report(!result ? result.error : QStringLiteral("response"));
                return;
            }
            append(page->photos);
            const auto rows = result.data.value(QStringLiteral("pictures")).toArray();
            snapshotBytes += QJsonDocument(rows).toJson(QJsonDocument::Compact).size();
            if (snapshotBytes <= 32 * 1024 * 1024)
                pages.append(rows);
            if (!page->next.isEmpty()) {
                readPage(page->next, {});
                return;
            }
            if (snapshotBytes <= 32 * 1024 * 1024)
                saveObject(folderKey(), {{QStringLiteral("pages"), pages}});
            report({});
        });
    }

    void appendSaved(const QJsonObject &snapshot)
    {
        for (const auto &rows : snapshot.value(QStringLiteral("pages")).toArray()) {
            const QJsonObject object{{QStringLiteral("pictures"), rows},
                                     {QStringLiteral("next"), QJsonValue::Null}};
            if (const auto page = IprProtocol::readPage(object, base, folder))
                append(page->photos);
        }
    }

    void append(const QList<IprProtocol::Photo> &entries)
    {
        QList<ImageListModel::RemoteRow> rows;
        for (const auto &entry : entries) {
            const auto id = QString::number(entry.id);
            if (photos.contains(id))
                continue;
            const auto name = entry.original ? entry.original->name : entry.name;
            const auto path = cache.path(accountKey, folder.toString(), entry.id, name, false);
            if (path.isEmpty())
                continue;
            photos.insert(id, entry);
            rows.append({id, safeLabel(entry.name, accounts.value(accountKey).token),
                         QUrl::fromLocalFile(path)});
        }
        if (!rows.isEmpty()) {
            postCurrent([rows](RemoteSources &owner) {
                if (owner.m_active)
                    owner.m_images.appendRemote(rows);
            });
        }
    }

    void file(const QString &id, bool thumbnail, quint64 generation)
    {
        if (generation != revision)
            return;
        const auto it = photos.constFind(id);
        if (it == photos.cend())
            return;
        const auto &entry = it.value();
        const auto handle = thumbnail ? entry.thumbnail : entry.original;
        const auto name = handle ? handle->name : entry.name;
        const auto path = cache.path(accountKey, folder.toString(), entry.id, name, thumbnail);
        if (cache.contains(path)) {
            ready(id, path, thumbnail);
            return;
        }
        if (!online || !handle) {
            if (!thumbnail)
                report(!online ? QStringLiteral("offline_file") : QStringLiteral("file_not_found"));
            return;
        }
        if (!thumbnail && original)
            return;
        const auto transfer = cache.download(path);
        if (!transfer)
            return;
        if (!thumbnail)
            postCurrent([](RemoteSources &owner) { owner.transfer(true, -1); });
        auto reply = client->getFile(handle->url, transfer, [this, generation, id, path, thumbnail](auto result) {
            if (generation != revision)
                return;
            if (!thumbnail) {
                original.clear();
                postCurrent([](RemoteSources &owner) { owner.transfer(false, -1); });
            }
            if (result)
                ready(id, path, thumbnail);
            else if (!thumbnail && result.error != QStringLiteral("cancelled"))
                report(result.error);
        }, thumbnail ? RemoteClient::Progress{} : [this, generation](qint64 received, qint64 total) {
            if (generation == revision && total > 0) {
                const double fraction = std::clamp(double(received) / total, 0.0, 1.0);
                postCurrent([fraction](RemoteSources &owner) { owner.transfer(true, fraction); });
            }
        });
        if (!thumbnail)
            original = reply;
    }

    void ready(const QString &id, const QString &path, bool thumbnail)
    {
        const auto url = QUrl::fromLocalFile(path);
        if (!thumbnail)
            cache.pin(path);
        postCurrent([id, url, thumbnail](RemoteSources &owner) {
            if (!owner.m_active)
                return;
            if (thumbnail)
                owner.m_images.setRemoteThumbnail(id, url);
            else
                emit owner.fileReady(url);
        });
    }

    void park(quint64 generation)
    {
        revision = generation;
        client->cancelAll();
        photos.clear();
        original.clear();
    }

    void stop(quint64 generation)
    {
        park(generation);
        online = false;
        accountKey.clear();
    }

    void cancelDownload()
    {
        if (original)
            original->abort();
    }

    RemoteCache cache;

private:
    void post(std::function<void(RemoteSources &)> update)
    {
        QMetaObject::invokeMethod(&ui, [owner = &ui, update = std::move(update)] {
            update(*owner);
        }, Qt::QueuedConnection);
    }

    void postCurrent(std::function<void(RemoteSources &)> update)
    {
        post([generation = revision, update = std::move(update)](RemoteSources &owner) {
            if (owner.m_revision == generation)
                update(owner);
        });
    }

    void report(const QString &code)
    {
        postCurrent([code](RemoteSources &owner) { owner.showMessage(code); });
    }

    bool publishFolders(const QJsonObject &object)
    {
        const auto values = IprProtocol::readFolders(object);
        if (!values)
            return false;
        QVariantList rows;
        for (const auto &entry : *values) {
            rows.append(QVariantMap{{QStringLiteral("id"), entry.id.toString(QUuid::WithoutBraces)},
                                    {QStringLiteral("name"), safeLabel(entry.name, accounts.value(accountKey).token)},
                                    {QStringLiteral("owner"), safeLabel(entry.owner, accounts.value(accountKey).token)}});
        }
        const auto key = accountKey;
        postCurrent([key, rows](RemoteSources &owner) {
            owner.m_account = key;
            owner.m_folders = rows;
            emit owner.accountChanged();
            emit owner.foldersChanged();
        });
        return true;
    }

    QString folderKey() const { return folder.toString(QUuid::WithoutBraces); }

    QJsonObject savedObject(const QString &name) const
    {
        QSettings settings(settingsFile, QSettings::IniFormat);
        return QJsonDocument::fromJson(settings.value(
            QStringLiteral("sources/") + accountKey + u'/' + name).toByteArray()).object();
    }

    void saveObject(const QString &name, const QJsonObject &data)
    {
        auto json = QJsonDocument(data).toJson(QJsonDocument::Compact);
        const auto token = accounts.value(accountKey).token;
        if (!token.isEmpty())
            json.replace(token, "[redacted]");
        QSettings settings(settingsFile, QSettings::IniFormat);
        settings.setValue(QStringLiteral("sources/") + accountKey + u'/' + name, json);
    }

    RemoteSources &ui;
    const QString settingsFile;
    CredentialStore::Vault vault;
    const int loopbackTimeout;
    RemoteClient *client = nullptr;
    QPointer<QNetworkReply> original;
    QMap<QString, Account> accounts;
    QString accountKey;
    QUrl base;
    QUuid folder;
    QHash<QString, IprProtocol::Photo> photos;
    QSet<QUrl> requested;
    QJsonArray pages;
    qsizetype pageSize = 200;
    qint64 snapshotBytes = 0;
    quint64 revision = 0;
    bool online = false;
};

RemoteSources::RemoteSources(ImageListModel &images, const QString &cacheRoot, const QString &settingsFile)
    : RemoteSources(images, cacheRoot, settingsFile, CredentialStore::systemVault(), 0)
{
}

RemoteSources::RemoteSources(ImageListModel &images, const QString &cacheRoot, const QString &settingsFile,
                             LoopbackForTests options)
    : RemoteSources(images, cacheRoot, settingsFile, std::move(options.vault), std::max(1, options.timeoutMs))
{
}

RemoteSources::RemoteSources(ImageListModel &images, const QString &cacheRoot, const QString &settingsFile,
                             CredentialStore::Vault vault, int loopbackTimeout)
    : m_images(images), m_worker(new Worker(*this, cacheRoot, settingsFile, std::move(vault), loopbackTimeout)),
      m_loopback(loopbackTimeout > 0)
{
    QFile definition(QStringLiteral(":/services/drive-photo.json"));
    if (definition.open(QIODevice::ReadOnly)) {
        if (const auto service = RemoteService::parse(definition.readAll())) {
            m_serviceAddress = service->base.toString();
            m_services.append(*service);
        }
    }
    const QDir definitions(QFileInfo(settingsFile).absolutePath() + QStringLiteral("/services"));
    for (const auto &name : definitions.entryList({QStringLiteral("*.json")}, QDir::Files | QDir::NoSymLinks)) {
        QFile file(definitions.filePath(name));
        if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024)
            continue;
        if (const auto service = RemoteService::parse(file.readAll())) {
            const auto duplicate = std::any_of(m_services.cbegin(), m_services.cend(), [&](const auto &known) {
                return known.id == service->id || known.base == service->base;
            });
            if (!duplicate)
                m_services.append(*service);
        }
    }
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
    send([](Worker &worker) { worker.start(); });
}

RemoteSources::~RemoteSources()
{
    m_thread.quit();
    m_thread.wait();
}

QVariantList RemoteSources::services() const
{
    QVariantList definitions;
    for (const auto &service : m_services)
        definitions.append(QVariantMap{{QStringLiteral("name"), service.name},
                                       {QStringLiteral("address"), service.base.toString()}});
    return definitions;
}

void RemoteSources::send(std::function<void(Worker &)> task)
{
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, task = std::move(task)] {
        task(*worker);
    }, Qt::QueuedConnection);
}

QString RemoteSources::message() const
{
    if (m_code.isEmpty())
        return {};
    if (m_code == QStringLiteral("address"))
        return tr("Saisissez une adresse HTTPS et un jeton valide.");
    if (m_code == QStringLiteral("needs_token"))
        return tr("Remplacez le jeton pour vous reconnecter. Les photos mises en cache restent disponibles.");
    if (m_code == QStringLiteral("offline_file"))
        return tr("Cette photo n’est pas dans le cache. Reconnectez-vous pour la télécharger.");
    if (m_code == QStringLiteral("vault_remove"))
        return tr("Impossible de supprimer le jeton du coffre système.");
    return IprProtocol::message(m_code);
}

void RemoteSources::showMessage(const QString &code)
{
    m_code = code;
    emit messageChanged();
}

void RemoteSources::transfer(bool downloading, double fraction)
{
    m_downloading = downloading;
    m_progress = fraction;
    emit transferChanged();
}

void RemoteSources::setActive(bool active)
{
    if (m_active != active) {
        m_active = active;
        emit activeChanged();
    }
}

void RemoteSources::connectAccount(const QString &address, const QString &token)
{
    auto service = RemoteService::fromAddress(address);
    if (!service && m_loopback)
        service = RemoteService::loopbackForTests(address);
    if (service) {
        for (const auto &known : m_services) {
            if (known.base == service->base) {
                service = known;
                break;
            }
        }
    }
    if (!service || !RemoteService::validToken(token)) {
        showMessage(QStringLiteral("address"));
        return;
    }
    leave();
    send([service = *service, token = token.toLatin1(), generation = m_revision](Worker &worker) {
        worker.connectAccount(service, token, generation);
    });
}

void RemoteSources::selectAccount(const QString &key)
{
    leave();
    m_account = key;
    m_folders.clear();
    emit accountChanged();
    emit foldersChanged();
    send([key, generation = m_revision](Worker &worker) { worker.selectAccount(key, generation); });
}

void RemoteSources::removeAccount(const QString &key)
{
    if (key == m_account) {
        leave();
        m_folders.clear();
        m_account.clear();
        emit accountChanged();
        emit foldersChanged();
    }
    send([key, generation = m_revision](Worker &worker) { worker.removeAccount(key, generation); });
}

void RemoteSources::selectFolder(const QString &id)
{
    const QUuid folder(id);
    if (folder.isNull() || m_account.isEmpty())
        return;
    ++m_revision;
    transfer(false, -1);
    setActive(true);
    m_images.setFolder({});
    send([folder, generation = m_revision](Worker &worker) { worker.selectFolder(folder, generation); });
}

void RemoteSources::openPhoto(const QString &id)
{
    if (!m_active || m_downloading)
        return;
    send([id, generation = m_revision](Worker &worker) { worker.file(id, false, generation); });
}

void RemoteSources::requestThumbnail(const QString &id)
{
    if (m_active)
        send([id, generation = m_revision](Worker &worker) { worker.file(id, true, generation); });
}

void RemoteSources::cancelDownload()
{
    send([](Worker &worker) { worker.cancelDownload(); });
}

void RemoteSources::leave()
{
    ++m_revision;
    if (m_active)
        m_images.setFolder({});
    setActive(false);
    transfer(false, -1);
    showMessage({});
    send([generation = m_revision](Worker &worker) { worker.park(generation); });
}

void RemoteSources::setCacheLimit(qint64 bytes)
{
    send([bytes](Worker &worker) { worker.cache.setLimit(bytes); });
}
