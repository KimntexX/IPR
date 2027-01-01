#include "LensSourceService.h"

#include "CameraProfileEngine.h"
#include "LensSource.h"
#include "UserMessage.h"

#include <QDesktopServices>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>

#include <utility>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace {
constexpr int TransferTimeoutMs = 30'000;
}

LensSourceService::Setup LensSourceService::systemSetup()
{
    Setup setup{LensfunDatabase::release(), {}, QUrl(QStringLiteral("https://helpx.adobe.com/camera-raw/desktop/dng-and-file-formats/adobe-dng-converter.html"))};
#ifdef Q_OS_WIN
    // The winget of Windows 10 and 11: Adobe's own installer, its hash checked by winget.
    if (const QString winget = QStandardPaths::findExecutable(QStringLiteral("winget")); !winget.isEmpty())
        setup.adobeInstaller = {winget, QStringLiteral("install"), QStringLiteral("--id"), QStringLiteral("Adobe.DNGConverter"),
                                QStringLiteral("--exact"), QStringLiteral("--source"), QStringLiteral("winget")};
#endif
    return setup;
}

LensSourceService::LensSourceService(QObject *parent) : LensSourceService(systemSetup(), parent) {}

LensSourceService::LensSourceService(Setup setup, QObject *parent) : QObject(parent), m_setup(std::move(setup))
{
    m_adobe = CameraProfileEngine::adobeLensProfilesInstalled();
    m_lensfun = LensfunDatabase::installedCommit();
    m_lensfunWithIpr = LensfunDatabase::installedWithIpr();
}

LensSourceService::~LensSourceService()
{
    if (m_reply) {
        m_reply->disconnect(this);
        m_reply->abort();
    }
    if (m_installer && m_installer->state() != QProcess::NotRunning) {
        // ~QProcess would kill an installation the user follows in its own window: it goes on
        // without IPR, so its object is left to the end of the program.
        m_installer->disconnect(this);
        (void)m_installer.release();
    }
}

QString LensSourceService::lensfunNotice() const
{
    return QStringLiteral("%1 — %2 (%3)").arg(m_setup.lensfun.credit, m_setup.lensfun.licence, m_setup.lensfun.licenceUrl);
}

void LensSourceService::refresh()
{
    const bool adobe = CameraProfileEngine::adobeLensProfilesInstalled();
    const QString lensfun = LensfunDatabase::installedCommit();
    const bool withIpr = LensfunDatabase::installedWithIpr();
    if (adobe == m_adobe && lensfun == m_lensfun && withIpr == m_lensfunWithIpr)
        return;
    m_adobe = adobe;
    m_lensfun = lensfun;
    m_lensfunWithIpr = withIpr;
    LensSource::sourcesChanged();
    emit stateChanged();
}

void LensSourceService::installLensfun()
{
    if (!m_task.isEmpty())
        return;
    if (!m_setup.lensfun.valid()) {
        finish(tr("La liste des fichiers de Lensfun manque dans IPR. Réinstallez IPR."));
        return;
    }
    m_task = QStringLiteral("lensfun");
    m_message.clear();
    m_contents.clear();
    m_received = 0;
    m_progress = 0;
    emit stateChanged();
    emit progressChanged();
    startFile();
}

QString LensSourceService::refused(const LensfunDatabase::File &file)
{
    return UserMessage::logged(tr("Un fichier de Lensfun n’est pas celui attendu. Rien n’a été installé ; recommencez plus tard."),
                               (file.name + QStringLiteral(": size or SHA-256 differs")).toUtf8().constData());
}

void LensSourceService::startFile()
{
    const LensfunDatabase::File &file = m_setup.lensfun.files[m_contents.size()];
    QNetworkRequest request(QUrl(m_setup.lensfun.url.arg(file.name)));
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("IPR"));
    request.setTransferTimeout(TransferTimeoutMs);
    m_reply = m_network.get(request);
    connect(m_reply, &QNetworkReply::downloadProgress, this, [this, expected = file.bytes](qint64 received, qint64) {
        if (received > expected) {   // not the pinned file: no need to receive the rest
            finish(refused(m_setup.lensfun.files[m_contents.size()]));
            m_reply->abort();
            return;
        }
        m_progress = double(m_received + received) / double(m_setup.lensfun.bytes);
        emit progressChanged();
    });
    connect(m_reply, &QNetworkReply::finished, this, &LensSourceService::fileFinished);
}

void LensSourceService::fileFinished()
{
    QNetworkReply *reply = m_reply;
    m_reply.clear();
    reply->deleteLater();
    if (m_task.isEmpty())   // cancelled or refused
        return;
    const LensfunDatabase::File &file = m_setup.lensfun.files[m_contents.size()];
    const QByteArray bytes = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
    if (reply->error() != QNetworkReply::NoError) {
        finish(UserMessage::logged(tr("IPR n’a pas pu télécharger Lensfun. Vérifiez la connexion Internet, puis recommencez."),
                                   (file.name + QStringLiteral(": ") + reply->errorString()).toUtf8().constData()));
        return;
    }
    if (!LensfunDatabase::matches(file, bytes)) {
        finish(refused(file));
        return;
    }
    m_received += bytes.size();
    m_contents.push_back(bytes);
    if (m_contents.size() < m_setup.lensfun.files.size()) {
        startFile();
        return;
    }
    QString error;
    const bool installed = LensfunDatabase::install(m_setup.lensfun, m_contents, &error);
    refresh();
    finish(installed ? tr("La base Lensfun est installée.") : error);
}

void LensSourceService::finish(const QString &message)
{
    m_task.clear();
    m_contents.clear();
    m_message = message;
    emit stateChanged();
}

void LensSourceService::cancel()
{
    if (m_task != QStringLiteral("lensfun"))
        return;
    finish(tr("Le téléchargement de Lensfun est annulé."));
    if (m_reply)
        m_reply->abort();   // its finished() finds no task and only frees it
}

void LensSourceService::openAdobePage()
{
    if (!QDesktopServices::openUrl(m_setup.adobePage)) {
        m_message = tr("IPR n’a pas pu ouvrir le navigateur. Cherchez « Adobe DNG Converter » sur le site d’Adobe.");
        emit stateChanged();
    }
}

void LensSourceService::installAdobe()
{
    if (!m_task.isEmpty())
        return;
    if (m_setup.adobeInstaller.isEmpty()) {
        openAdobePage();
        return;
    }
    m_installer = std::make_unique<QProcess>();
    m_installer->setProgram(m_setup.adobeInstaller.first());
    m_installer->setArguments(m_setup.adobeInstaller.mid(1));
#ifdef Q_OS_WIN
    // In its own console, where the user reads Adobe's terms and answers; without this, a
    // windowed program gives it none, and its questions would wait unseen.
    m_installer->setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *arguments) {
        arguments->flags &= ~DWORD(CREATE_NO_WINDOW);
        arguments->flags |= CREATE_NEW_CONSOLE;
        arguments->startupInfo->dwFlags &= ~DWORD(STARTF_USESTDHANDLES);
    });
#endif
    connect(m_installer.get(), &QProcess::finished, this, &LensSourceService::adobeFinished);
    connect(m_installer.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(UserMessage::logged(tr("L’installation de DNG Converter n’a pas démarré. Téléchargez-le depuis le site d’Adobe."),
                                       m_installer->errorString().toUtf8().constData()));
    });
    m_task = QStringLiteral("adobe");
    m_message.clear();
    emit stateChanged();
    m_installer->start();
}

void LensSourceService::adobeFinished(int code, QProcess::ExitStatus status)
{
    LensSource::sourcesChanged();   // an update may bring lenses to a folder that was already there
    refresh();
    // The profiles say whether it worked: winget also ends with an error when DNG Converter is there.
    if (m_adobe) {
        finish(tr("Les profils d’objectif d’Adobe sont installés."));
        return;
    }
    finish(UserMessage::logged(tr("IPR ne trouve pas les profils d’Adobe. Si DNG Converter n’est pas installé, recommencez ou téléchargez-le depuis le site d’Adobe."),
                               QStringLiteral("DNG Converter installer: exit code %1, status %2").arg(code).arg(int(status)).toUtf8().constData()));
}
