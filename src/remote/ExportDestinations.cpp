#include "ExportDestinations.h"

#include "CredentialStore.h"
#include "IprDestination.h"
#include "IprProtocol.h"
#include "imageeditor.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace {

struct AccountEntry {
    RemoteService::Definition service;
    qint64 id;
    QString name;
    QByteArray token;
    QStringList scopes;
    bool persisted;
};

QStringList knownScopes(const QStringList &scopes)
{
    QStringList result;
    for (const auto &scope : {QStringLiteral("read"), QStringLiteral("upload")}) {
        if (scopes.contains(scope))
            result.append(scope);
    }
    return result;
}

QString keyOf(const AccountEntry &entry)
{
    return RemoteService::accountKey(entry.service, entry.id);
}

QString safeLabel(const QString &label, const QByteArray &token)
{
    auto result = label;
    if (!token.isEmpty())
        result.replace(QString::fromLatin1(token), QStringLiteral("••••"));
    return result;
}

QList<RemoteService::Definition> serviceDefinitions(const QString &settingsFile)
{
    QList<RemoteService::Definition> definitions;
    const auto load = [&](const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 64 * 1024)
            return;
        const auto definition = RemoteService::parse(file.readAll());
        if (!definition)
            return;
        const auto alreadyAdded = std::any_of(definitions.cbegin(), definitions.cend(), [&](const auto &known) {
            return known.base == definition->base || known.id == definition->id;
        });
        if (!alreadyAdded)
            definitions.append(*definition);
    };
    load(QStringLiteral(":/services/drive-photo.json"));
    const QDir folder(QFileInfo(settingsFile).absolutePath() + QStringLiteral("/services"));
    for (const auto &name : folder.entryList({QStringLiteral("*.json")}, QDir::Files | QDir::NoSymLinks))
        load(folder.filePath(name));
    return definitions;
}

bool canContinue(const QString &error)
{
    return error == QStringLiteral("file_missing") || error == QStringLiteral("file_too_large")
        || error == QStringLiteral("unsupported_type") || error == QStringLiteral("invalid_image")
        || error == QStringLiteral("checksum_mismatch");
}

} // namespace

class ExportDestinations::Worker final : public QObject {
public:
    Worker(ExportDestinations &ui, QString path, CredentialStore::Vault vault, int loopbackTimeout)
        : m_ui(ui), m_path(std::move(path)), m_vault(std::move(vault)), m_loopbackTimeout(loopbackTimeout) {}

    void start()
    {
        m_client = m_loopbackTimeout > 0 ? new IprDestination(IprDestination::LoopbackForTests{m_loopbackTimeout}, this)
                                         : new IprDestination(this);
        QSettings settings(m_path, QSettings::IniFormat);
        const auto entries = QJsonDocument::fromJson(settings.value(QStringLiteral("accounts")).toByteArray()).array();
        for (const auto &value : entries) {
            const auto row = value.toObject();
            auto service = RemoteService::parse(QJsonDocument(row).toJson());
            if (!service && m_loopbackTimeout > 0)
                service = RemoteService::loopbackForTests(row.value(QStringLiteral("base_url")).toString());
            const auto id = row.value(QStringLiteral("user_id")).toInteger();
            if (!service || id <= 0)
                continue;
            QStringList scopes;
            for (const auto &scope : row.value(QStringLiteral("scopes")).toArray()) {
                if (scope.isString())
                    scopes.append(scope.toString());
            }
            AccountEntry account{*service, id, row.value(QStringLiteral("user_name")).toString(),
                                 {}, knownScopes(scopes), row.value(QStringLiteral("persisted")).toBool()};
            m_entries.insert(keyOf(account), account);
        }
        publishAccounts();
    }

    void add(RemoteService::Definition service, QByteArray token)
    {
        m_client->configure(service.base, token);
        m_client->account([this, service, token](const auto &account, const QString &error) {
            if (!error.isEmpty()) {
                configured(error);
                return;
            }
            AccountEntry entry{service, account.userId, safeLabel(account.userName, token),
                               token, knownScopes(account.scopes), false};
            const auto key = keyOf(entry);
            entry.persisted = m_vault.write(key, token);
            // Keep the key addressable for deletion when updating an existing vault entry fails.
            if (!entry.persisted && m_entries.value(key).persisted && !m_vault.remove(key)) {
                configured(QStringLiteral("vault_write"));
                return;
            }
            m_entries.insert(key, entry);
            save();
            publishAccounts();
            configured({});
        });
    }

    void remove(const QString &key)
    {
        const auto entry = m_entries.value(key);
        if (entry.persisted && !m_vault.remove(key)) {
            configured(QStringLiteral("vault_remove"));
            return;
        }
        if (m_active == key) {
            m_client->configure({}, {});
            m_active.clear();
        }
        m_entries.remove(key);
        QSettings settings(m_path, QSettings::IniFormat);
        settings.remove(QStringLiteral("last-folder/") + key);
        save();
        publishAccounts();
        configured({});
    }

    void loadFolders(const QString &key, quint64 revision)
    {
        m_revision = revision;
        m_active.clear();
        // Cancel a request queued for the previous account before reading a possibly locked vault.
        m_client->abort();
        auto it = m_entries.find(key);
        if (it == m_entries.end()) {
            loaded({}, {}, QStringLiteral("needs_token"));
            return;
        }
        if (it->token.isEmpty() && it->persisted)
            it->token = m_vault.read(key);
        if (!RemoteService::validToken(QString::fromLatin1(it->token))) {
            loaded({}, {}, QStringLiteral("needs_token"));
            return;
        }

        m_client->configure(it->service.base, it->token);
        m_client->account([this, key, revision](const auto &account, QString error) {
            if (m_revision != revision)
                return;
            if (error.isEmpty() && account.userId != m_entries.value(key).id)
                error = QStringLiteral("invalid_token");
            if (!error.isEmpty()) {
                loaded({}, {}, error);
                return;
            }
            auto &entry = m_entries[key];
            entry.scopes = knownScopes(account.scopes);
            save();
            publishAccounts();
            m_active = key;
            m_client->folders([this, key, revision](const auto &folders, const QString &error) {
                if (m_revision != revision)
                    return;
                QVariantList choices;
                const auto token = m_entries.value(key).token;
                for (const auto &folder : folders) {
                    choices.append(QVariantMap{
                        {QStringLiteral("id"), folder.id.toString(QUuid::WithoutBraces)},
                        {QStringLiteral("label"), safeLabel(folder.owner.isEmpty() ? folder.name
                                             : folder.name + QStringLiteral(" · ") + folder.owner, token)},
                        {QStringLiteral("owner"), safeLabel(folder.owner, token)},
                        {QStringLiteral("webUrl"), folder.webUrl}});
                }
                QSettings settings(m_path, QSettings::IniFormat);
                loaded(choices, settings.value(QStringLiteral("last-folder/") + key).toString(),
                       error.isEmpty() && choices.isEmpty() ? QStringLiteral("empty_folders") : error);
            });
        });
    }

    void remember(const QString &folder)
    {
        if (!m_active.isEmpty()) {
            QSettings settings(m_path, QSettings::IniFormat);
            settings.setValue(QStringLiteral("last-folder/") + m_active, folder);
        }
    }

    void upload(const QUuid &folder, const QString &path, std::shared_ptr<QTemporaryDir> directory,
                const ExportDestination::CancelFlag &cancel)
    {
        m_client->send(folder, path, cancel, [this](qint64 sent, qint64 total) {
            if (total > 0) {
                const double progress = std::clamp(double(sent) / total, 0.0, 1.0);
                post([progress](ExportDestinations &ui) {
                    if (ui.m_busy && !ui.m_cancelling) {
                        ui.m_progress = progress;
                        emit ui.changed();
                    }
                });
            }
        }, [this, directory = std::move(directory)](qint64, const QString &error) {
            Q_UNUSED(directory);
            post([error](ExportDestinations &ui) { ui.fileFinished(error, true); });
        });
    }

    void abort() { m_client->abort(); }

private:
    void post(std::function<void(ExportDestinations &)> operation)
    {
        QMetaObject::invokeMethod(&m_ui, [owner = &m_ui, operation = std::move(operation)] {
            operation(*owner);
        }, Qt::QueuedConnection);
    }

    void configured(const QString &error)
    {
        post([error](ExportDestinations &ui) {
            ui.m_configuring = false;
            ui.m_accountError = error;
            emit ui.accountsChanged();
        });
    }

    void loaded(const QVariantList &folders, const QString &last, const QString &error)
    {
        post([folders, last, error, revision = m_revision](ExportDestinations &ui) {
            if (ui.m_revision != revision)
                return;
            ui.m_folders = folders;
            ui.m_lastFolder = last;
            ui.m_error = error;
            ui.m_loading = false;
            emit ui.foldersChanged();
            emit ui.changed();
        });
    }

    void publishAccounts()
    {
        QVariantList rows;
        for (const auto &entry : std::as_const(m_entries)) {
            rows.append(QVariantMap{{QStringLiteral("key"), keyOf(entry)},
                                    {QStringLiteral("name"), entry.name},
                                    {QStringLiteral("label"), entry.name + QStringLiteral(" · ") + entry.service.name},
                                    {QStringLiteral("server"), entry.service.name},
                                    {QStringLiteral("address"), entry.service.base.toString()},
                                    {QStringLiteral("temporary"), !entry.persisted},
                                    {QStringLiteral("scopes"), entry.scopes}});
        }
        post([rows](ExportDestinations &ui) {
            ui.m_accounts = rows;
            emit ui.accountsChanged();
        });
    }

    void save()
    {
        QJsonArray rows;
        for (const auto &entry : std::as_const(m_entries)) {
            rows.append(QJsonObject{
                {QStringLiteral("id"), entry.service.id}, {QStringLiteral("name"), entry.service.name},
                {QStringLiteral("protocol"), QStringLiteral("ipr-v1")},
                {QStringLiteral("auth"), QStringLiteral("token")},
                {QStringLiteral("base_url"), entry.service.base.toString(QUrl::FullyEncoded)},
                {QStringLiteral("user_id"), entry.id}, {QStringLiteral("user_name"), entry.name},
                {QStringLiteral("persisted"), entry.persisted},
                {QStringLiteral("scopes"), QJsonArray::fromStringList(entry.scopes)}});
        }
        QSettings settings(m_path, QSettings::IniFormat);
        settings.setValue(QStringLiteral("accounts"), QJsonDocument(rows).toJson(QJsonDocument::Compact));
    }

    ExportDestinations &m_ui;
    const QString m_path;
    CredentialStore::Vault m_vault;
    const int m_loopbackTimeout;
    ExportDestination::Client *m_client = nullptr;
    QMap<QString, AccountEntry> m_entries;
    QString m_active;
    quint64 m_revision = 0;
};

ExportDestinations::ExportDestinations(ImageEditor &editor, const QString &settingsFile)
    : ExportDestinations(editor, settingsFile, CredentialStore::systemVault(), {}, 0)
{
}

ExportDestinations::ExportDestinations(ImageEditor &editor, const QString &settingsFile, LoopbackForTests options)
    : ExportDestinations(editor, settingsFile, std::move(options.vault), std::move(options.scratch),
                         std::max(1, options.timeoutMs))
{
}

ExportDestinations::ExportDestinations(ImageEditor &editor, const QString &settingsFile, CredentialStore::Vault vault,
                                       QString scratch, int loopbackTimeout)
    : m_editor(editor), m_services(serviceDefinitions(settingsFile)), m_scratch(std::move(scratch)),
      m_loopback(loopbackTimeout > 0), m_worker(new Worker(*this, settingsFile, std::move(vault), loopbackTimeout))
{
    connect(&m_editor, &ImageEditor::destinationExported, this, &ExportDestinations::exported);
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    m_thread.start();
    dispatch([](Worker &worker) { worker.start(); });
}

ExportDestinations::~ExportDestinations()
{
    if (m_cancel)
        m_cancel->store(true);
    m_thread.quit();
    m_thread.wait();
}

void ExportDestinations::dispatch(std::function<void(Worker &)> operation)
{
    QMetaObject::invokeMethod(m_worker, [worker = m_worker, operation = std::move(operation)] {
        operation(*worker);
    }, Qt::QueuedConnection);
}

QVariantList ExportDestinations::services() const
{
    QVariantList rows;
    for (const auto &service : m_services)
        rows.append(QVariantMap{{QStringLiteral("name"), service.name},
                                 {QStringLiteral("address"), service.base.toString()}});
    return rows;
}

QString ExportDestinations::accountMessage() const
{
    if (m_accountError.isEmpty())
        return {};
    if (m_accountError == QStringLiteral("address"))
        return tr("Saisissez une adresse HTTPS et un jeton d’envoi valide.");
    if (m_accountError == QStringLiteral("vault_remove"))
        return tr("Impossible de supprimer le jeton du coffre système.");
    if (m_accountError == QStringLiteral("vault_write"))
        return tr("Le coffre système a refusé le remplacement du jeton.");
    return IprProtocol::message(m_accountError);
}

QString ExportDestinations::message() const
{
    if (m_busy) {
        if (m_cancelling)
            return tr("Annulation en cours…");
        return m_rendering ? tr("Préparation du JPEG…") : tr("Envoi en cours…");
    }
    if (m_finished) {
        return tr("Envoyées : %1 · En échec : %2 · Restantes : %3")
            .arg(m_sent).arg(m_failures.size()).arg(m_files.size() - m_next);
    }
    if (m_loading)
        return tr("Vérification des droits et chargement des dossiers…");
    if (m_error == QStringLiteral("needs_token"))
        return tr("Ajoutez ou remplacez le jeton dans les préférences d’envoi.");
    if (m_error == QStringLiteral("empty_folders"))
        return tr("Ce compte ne peut envoyer de photos dans aucun dossier.");
    return m_error.isEmpty() ? QString{} : IprProtocol::message(m_error);
}

void ExportDestinations::connectAccount(const QString &address, const QString &token)
{
    if (m_busy || m_configuring || m_loading)
        return;
    auto service = RemoteService::fromAddress(address);
    if (!service && m_loopback)
        service = RemoteService::loopbackForTests(address);
    if (!service || !RemoteService::validToken(token) || service->base.toString(QUrl::FullyEncoded).contains(token)) {
        m_accountError = QStringLiteral("address");
        emit accountsChanged();
        return;
    }
    for (const auto &configured : m_services) {
        if (configured.base == service->base) {
            service = configured;
            break;
        }
    }
    m_accountError.clear();
    m_configuring = true;
    emit accountsChanged();
    dispatch([service = *service, token = token.toLatin1()](Worker &worker) { worker.add(service, token); });
}

void ExportDestinations::removeAccount(const QString &key)
{
    if (m_busy || m_configuring || m_loading || key.isEmpty())
        return;
    m_accountError.clear();
    m_configuring = true;
    emit accountsChanged();
    dispatch([key](Worker &worker) { worker.remove(key); });
}

void ExportDestinations::prepare(bool selection, int quality)
{
    if (m_busy || m_configuring)
        return;
    m_selection = selection;
    m_quality = std::clamp(quality, 1, 100);
    m_files.clear();
    m_failures.clear();
    m_error.clear();
    m_photo.clear();
    m_folderUrl.clear();
    m_next = 0;
    m_sent = 0;
    m_progress = -1;
    m_finished = false;
    if (selection) {
        for (const auto &url : m_editor.selectedImageUrls()) {
            const auto path = QUrl(url).toLocalFile();
            if (!path.isEmpty())
                m_files.append(path);
        }
        m_files.sort();
    } else if (m_editor.hasImage()) {
        const auto name = m_editor.imageDetails().value(QStringLiteral("name")).toString();
        if (!name.isEmpty())
            m_files.append(name);
    }
    auto key = m_selectedAccount;
    const auto found = std::any_of(m_accounts.cbegin(), m_accounts.cend(), [&](const auto &row) {
        return row.toMap().value(QStringLiteral("key")).toString() == key;
    });
    if (!found)
        key = m_accounts.value(0).toMap().value(QStringLiteral("key")).toString();
    selectAccount(key);
}

void ExportDestinations::selectAccount(const QString &key)
{
    if (m_busy || m_finished || m_configuring)
        return;
    ++m_revision;
    m_selectedAccount = key;
    m_folders.clear();
    m_lastFolder.clear();
    m_error = key.isEmpty() ? QStringLiteral("needs_token") : QString{};
    m_loading = !key.isEmpty();
    emit foldersChanged();
    emit changed();
    if (m_loading)
        dispatch([key, revision = m_revision](Worker &worker) { worker.loadFolders(key, revision); });
}

void ExportDestinations::sendTo(const QString &folder)
{
    if (m_busy || m_finished || m_configuring || m_loading || m_files.isEmpty())
        return;
    const auto found = std::find_if(m_folders.cbegin(), m_folders.cend(), [&](const auto &row) {
        return row.toMap().value(QStringLiteral("id")).toString() == folder;
    });
    m_destination = QUuid(folder);
    if (m_destination.isNull() || found == m_folders.cend())
        return;
    m_folderUrl = found->toMap().value(QStringLiteral("webUrl")).toUrl();
    m_cancel = std::make_shared<std::atomic_bool>(false);
    m_busy = true;
    dispatch([folder](Worker &worker) { worker.remember(folder); });
    exportNext();
}

void ExportDestinations::exportNext()
{
    if (!m_busy)
        return;
    if (m_cancelling || m_next >= m_files.size()) {
        finish();
        return;
    }
    const auto file = m_files.at(m_next);
    m_photo = QFileInfo(file).fileName();
    m_rendering = true;
    m_progress = -1;
    emit changed();
    m_directory = m_scratch.isEmpty() ? std::make_shared<QTemporaryDir>()
        : std::make_shared<QTemporaryDir>(QDir(m_scratch).filePath(QStringLiteral("IPR-XXXXXX")));
    if (!m_directory->isValid()) {
        fileFinished(tr("Impossible de créer le dossier d’export temporaire."), false);
        return;
    }
    const auto name = QFileInfo(file).completeBaseName() + QStringLiteral("-IPR.jpg");
    const bool started = m_selection ? m_editor.exportSelectionFileForDestination(file, m_quality, m_directory)
        : m_editor.exportPhotoForDestination(m_directory->filePath(name), m_quality, m_directory);
    if (!started)
        fileFinished(tr("Impossible de préparer cette photo pour l’envoi."), false);
}

void ExportDestinations::exported(const QString &path, const QString &error)
{
    if (!m_busy || !m_rendering)
        return;
    if (m_cancelling) {
        finish();
        return;
    }
    if (path.isEmpty()) {
        fileFinished(error.isEmpty() ? tr("L’export JPEG a échoué.") : error, false);
        return;
    }
    m_rendering = false;
    emit changed();
    dispatch([path, folder = m_destination, directory = m_directory, cancel = m_cancel](Worker &worker) mutable {
        worker.upload(folder, path, std::move(directory), cancel);
    });
}

void ExportDestinations::fileFinished(const QString &error, bool fromServer)
{
    if (!m_busy)
        return;
    if (m_cancelling && error == QStringLiteral("cancelled")) {
        finish();
        return;
    }
    ++m_next;
    m_directory.reset();
    if (error.isEmpty()) {
        ++m_sent;
    } else {
        const auto detail = fromServer ? IprProtocol::message(error) : error;
        m_failures.append(tr("%1 — %2").arg(m_photo, detail));
    }
    if (m_cancelling || (fromServer && !error.isEmpty() && !canContinue(error))) {
        finish();
        return;
    }
    QTimer::singleShot(0, this, &ExportDestinations::exportNext);
}

void ExportDestinations::finish()
{
    m_directory.reset();
    m_cancel.reset();
    m_busy = false;
    m_rendering = false;
    m_cancelling = false;
    m_finished = true;
    m_progress = -1;
    emit changed();
}

void ExportDestinations::cancel()
{
    if (!m_busy || m_cancelling)
        return;
    m_cancelling = true;
    if (m_cancel)
        m_cancel->store(true);
    emit changed();
    if (m_rendering) {
        if (m_selection)
            m_editor.cancelBatchExport();
    } else {
        dispatch([](Worker &worker) { worker.abort(); });
    }
}
