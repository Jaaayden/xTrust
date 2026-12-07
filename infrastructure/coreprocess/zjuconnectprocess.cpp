#include "zjuconnectprocess.h"
#include "infrastructure/coreprocess/corecommandbuilder.h"
#include "infrastructure/coreprocess/consoleoutputdecoder.h"
#include "infrastructure/coreprocess/coreoutputparser.h"
#include "infrastructure/network/socks5healthproxy.h"
#include "infrastructure/platform/privileges.h"
#include "infrastructure/storage/applicationpaths.h"
#include <qcontainerfwd.h>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTimer>

namespace
{
quint16 allocateEphemeralLoopbackPort(quint16 excludedPort)
{
    for (int attempt = 0; attempt < 16; ++attempt)
    {
        QTcpServer probe;
        if (!probe.listen(QHostAddress::LocalHost, 0))
        {
            continue;
        }
        const quint16 candidate = probe.serverPort();
        probe.close();
        if (candidate != 0 && candidate != excludedPort)
        {
            return candidate;
        }
    }
    return 0;
}
} // namespace

ZjuConnectProcess::ZjuConnectProcess(QObject *parent)
    : CoreProcess(parent),
      socks5HealthProxy(new Socks5HealthProxy(this))
{
    zjuConnectProcess = new QProcess(this);

    connect(zjuConnectProcess, &QProcess::readyReadStandardOutput, this, [this]()
    {
        processOutput(standardOutputBuffer, zjuConnectProcess->readAllStandardOutput());
    });

    connect(zjuConnectProcess, &QProcess::readyReadStandardError, this, [this]()
    {
        processOutput(standardErrorBuffer, zjuConnectProcess->readAllStandardError());
    });

    connect(zjuConnectProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err)
    {
        Q_UNUSED(err);
        if (stopRequested)
        {
            return;
        }
        QString errorString = zjuConnectProcess->errorString();
        qWarning().noquote() << "退出原因：" + errorString;

        if (errorString.contains("No such file or directory") || errorString.contains("not found") || errorString.contains("找不到"))
        {
            qWarning().noquote() << "核心路径：" + zjuConnectProcess->program();
            emit error(ZJU_ERROR::PROGRAM_NOT_FOUND);
        }
    });

    connect(zjuConnectProcess, &QProcess::finished, this, [this]()
    {
        if (socks5HealthProxy != nullptr)
        {
            socks5HealthProxy->stop();
        }
        processOutput(standardOutputBuffer, zjuConnectProcess->readAllStandardOutput(), true);
        processOutput(standardErrorBuffer, zjuConnectProcess->readAllStandardError(), true);
        stopRequested = false;
        authExpiredReported = false;
        qInfo().noquote() << "退出原因：进程已结束";
        emit finished();
    });
}

void ZjuConnectProcess::processOutput(CoreOutputBuffer &buffer, const QByteArray &data, bool flushPending)
{
    QList<QByteArray> lines = buffer.append(data);

    if (buffer.hasPendingData())
    {
        if (flushPending || CoreOutputParser::hasInteractivePrompt(buffer.pendingData()))
        {
            lines.append(buffer.takePendingData());
        }
    }

    processOutputLines(lines);
}

void ZjuConnectProcess::processOutputLines(const QList<QByteArray> &lines)
{
    if (lines.isEmpty())
    {
        return;
    }

    QStringList outputLines;
    outputLines.reserve(lines.size());
    for (const QByteArray &line : lines)
    {
        outputLines.append(ConsoleOutputDecoder::decode(line));
    }

    const QString output = outputLines.join('\n');
    emit outputRead(output);

    for (const QString &line : outputLines)
    {
        switch (CoreOutputParser::parse(line))
        {
        case CoreOutputEvent::AskSudoPassword:
            emit askSudoPass();
            break;
        case CoreOutputEvent::GraphCaptcha:
            emit graphCaptcha(CoreOutputParser::graphCaptchaFile(line));
            break;
        case CoreOutputEvent::SmsCodeWithSkipOption:
            emit smsCode(true);
            break;
        case CoreOutputEvent::SmsCode:
            emit smsCode(false);
            break;
        case CoreOutputEvent::TotpCode:
            emit totpCode();
            break;
        case CoreOutputEvent::RandCode:
            emit randCode();
            break;
        case CoreOutputEvent::RadiusCodeWithSkipOption:
            emit radiusCode(true);
            break;
        case CoreOutputEvent::SsoCallback:
            emit ssoAuth();
            break;
        case CoreOutputEvent::ClientStarted:
            if (socks5HealthProxy != nullptr)
            {
                socks5HealthProxy->setHealthy(true);
            }
            emit connectionEstablished();
            break;
        case CoreOutputEvent::CaptchaFailed:
            emit error(ZJU_ERROR::CAPTCHA_FAILED);
            break;
        case CoreOutputEvent::AccessDenied:
            emit error(ZJU_ERROR::ACCESS_DENIED);
            break;
        case CoreOutputEvent::ListenFailed:
            emit error(ZJU_ERROR::LISTEN_FAILED);
            break;
        case CoreOutputEvent::InvalidCredentials:
            emit error(ZJU_ERROR::INVALID_DETAIL);
            break;
        case CoreOutputEvent::BruteForceBlocked:
            emit error(ZJU_ERROR::BRUTE_FORCE);
            break;
        case CoreOutputEvent::LoginFailed:
            emit error(ZJU_ERROR::OTHER_LOGIN_FAILED);
            break;
        case CoreOutputEvent::InteractiveError:
            emit error(ZJU_ERROR::INTERACTIVE_ERROR);
            break;
        case CoreOutputEvent::AuthNotAvailable:
            emit error(ZJU_ERROR::AUTH_NOT_AVAILABLE);
            break;
        case CoreOutputEvent::AuthExpired:
            if (socks5HealthProxy != nullptr)
            {
                socks5HealthProxy->setHealthy(false);
            }
            if (!authExpiredReported)
            {
                authExpiredReported = true;
                qWarning().noquote()
                    << QStringLiteral("检测到会话认证已过期（invalid SID），正在终止核心进程以更新连接状态");
                emit error(ZJU_ERROR::AUTH_EXPIRED);
            }
            break;
        case CoreOutputEvent::ClientFailed:
            emit error(ZJU_ERROR::CLIENT_FAILED);
            break;
        case CoreOutputEvent::CorePanic:
            emit error(ZJU_ERROR::OTHER);
            break;
        case CoreOutputEvent::None:
            break;
        }
    }
}

QString ZjuConnectProcess::copyCoreForAppImage(const QString &programPath)
{
#if defined(Q_OS_UNIX)
    static QString cachedSourcePath;
    static QString cachedTempPath;

    if (!qEnvironmentVariableIsSet("APPIMAGE")) {
        return programPath;
    }

    if (cachedSourcePath == programPath && !cachedTempPath.isEmpty() && QFileInfo::exists(cachedTempPath)) {
        return cachedTempPath;
    }

    const QFileInfo sourceInfo(programPath);
    if (!sourceInfo.exists() || !sourceInfo.isFile()) {
        return programPath;
    }

    const QString tempRoot = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                             + "/xTrust-" + QString::number(QCoreApplication::applicationPid());
    QDir().mkpath(tempRoot);

    const QString tempPath = tempRoot + "/" + sourceInfo.fileName();
    if (QFileInfo::exists(tempPath)) {
        QFile::remove(tempPath);
    }

    if (!QFile::copy(programPath, tempPath)) {
        return programPath;
    }

    QFile::setPermissions(tempPath,
                          QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
                          QFileDevice::ReadGroup | QFileDevice::ExeGroup |
                          QFileDevice::ReadOther | QFileDevice::ExeOther);
    cachedSourcePath = programPath;
    cachedTempPath = tempPath;
    return tempPath;
#else
    return programPath;
#endif
}

void ZjuConnectProcess::start(const ConnectionProfile &profile)
{
    stopRequested = false;
    authExpiredReported = false;
    ++processGeneration;

    if (socks5HealthProxy != nullptr)
    {
        socks5HealthProxy->stop();
    }

    ConnectionProfile effectiveProfile = profile;
    const QString configuredSocksBind = profile.proxy.socksBind.trimmed();
    if (!configuredSocksBind.isEmpty())
    {
        QHostAddress listenHost;
        quint16 listenPort = 0;
        if (Socks5HealthProxy::parseBindAddress(configuredSocksBind, listenHost, listenPort)
            && listenPort > 0)
        {
            const quint16 upstreamPort = allocateEphemeralLoopbackPort(listenPort);
            if (upstreamPort == 0
                || !socks5HealthProxy->start(listenHost, listenPort, upstreamPort))
            {
                qWarning().noquote()
                    << QStringLiteral("SOCKS5 健康检查代理监听失败（%1）：%2")
                           .arg(configuredSocksBind, socks5HealthProxy->errorString());
                emit error(ZJU_ERROR::LISTEN_FAILED);
                emit finished();
                return;
            }
            socks5HealthProxy->setHealthy(false);
            effectiveProfile.proxy.socksBind = QStringLiteral("127.0.0.1:%1").arg(upstreamPort);
            qInfo().noquote()
                << QStringLiteral("SOCKS5 健康检查前置代理已监听 %1（测活域名 http://%2/ -> 上游 127.0.0.1:%3）")
                       .arg(configuredSocksBind, QString::fromLatin1(Socks5HealthProxy::HealthCheckDomain))
                       .arg(upstreamPort);
        }
    }

    CoreRuntimePaths runtimePaths;

    // Both protocols can require a graph captcha. The UI chooses the response
    // format according to the active protocol.
    if (tempDir == nullptr)
    {
        tempDir = std::make_unique<QTemporaryDir>();
        tempDir->setAutoRemove(true);
    }
    runtimePaths.graphCodeFile = tempDir->filePath("graph.jpg");

    if (effectiveProfile.endpoint.protocol == "atrust")
    {
        runtimePaths.clientDataFile = ApplicationPaths::clientDataFile(effectiveProfile.profileId);
    }

    const ApplicationPaths::DebugArtifactPaths debugPaths =
        ApplicationPaths::createDebugArtifactFiles(
            effectiveProfile.profileId,
            effectiveProfile.debug.capturePcap,
            effectiveProfile.debug.exportTlsKeys
        );
    runtimePaths.debugPcapFile = debugPaths.pcapFile;
    runtimePaths.debugTlsLogFile = debugPaths.tlsLogFile;

    const CoreCommand command = CoreCommandBuilder::build(effectiveProfile, runtimePaths);
    qInfo().noquote() << "VPN 启动！参数：" + command.loggableCommandLine();

    if (!effectiveProfile.credentials.totpSecret.isEmpty())
    {
        qInfo().noquote() << "使用了 TOTP";
    }
    if (effectiveProfile.endpoint.protocol == "easyconnect"
        && !effectiveProfile.credentials.certFile.isEmpty())
    {
        qInfo().noquote() << "使用了证书文件";
    }

    QString programToStart = effectiveProfile.program;
    QStringList finalArgs = command.arguments;
    QProcessEnvironment processEnvironment = QProcessEnvironment::systemEnvironment();
    for (const QString &name : command.clearedEnvironmentVariables)
    {
        processEnvironment.remove(name);
    }
    for (auto iterator = command.environmentVariables.cbegin();
         iterator != command.environmentVariables.cend(); ++iterator)
    {
        processEnvironment.insert(iterator.key(), iterator.value());
    }

#if defined(Q_OS_UNIX)
    if (effectiveProfile.tunnel.tunMode && !Privileges::isElevated())
    {
        programToStart = copyCoreForAppImage(programToStart);

        QStringList sudoArgs;
        sudoArgs << "-p" << "SUDO_ASK_PASS";
        sudoArgs << "-S";
        if (!command.environmentVariables.isEmpty())
        {
            sudoArgs << "--preserve-env=" + command.environmentVariables.keys().join(',');
        }
        sudoArgs << programToStart << finalArgs;
        programToStart = "sudo";
        finalArgs = sudoArgs;
    }
#endif

    zjuConnectProcess->setProcessEnvironment(processEnvironment);
    zjuConnectProcess->start(programToStart, finalArgs);
    zjuConnectProcess->waitForStarted(5000);
    if (zjuConnectProcess->state() == QProcess::NotRunning)
    {
        if (socks5HealthProxy != nullptr)
        {
            socks5HealthProxy->stop();
        }
        emit finished();
    }
    else
    {
        emit started();
    }
}

void ZjuConnectProcess::stop()
{
    if (socks5HealthProxy != nullptr)
    {
        socks5HealthProxy->setHealthy(false);
    }

    if (zjuConnectProcess->state() == QProcess::NotRunning)
    {
        if (socks5HealthProxy != nullptr)
        {
            socks5HealthProxy->stop();
        }
        return;
    }

    if (!stopRequested)
    {
        stopRequested = true;
        zjuConnectProcess->terminate();
        const quint64 generationAtStop = processGeneration;
        QTimer::singleShot(3000, this, [this, generationAtStop]()
        {
            if (processGeneration == generationAtStop
                && zjuConnectProcess != nullptr
                && zjuConnectProcess->state() != QProcess::NotRunning)
            {
                qWarning().noquote() << QStringLiteral("核心进程未能及时退出，强制终止");
                zjuConnectProcess->kill();
            }
        });
    }
    else
    {
        zjuConnectProcess->kill();
    }
}

void ZjuConnectProcess::writeInput(const QByteArray &data)
{
    zjuConnectProcess->write(data);
}

ZjuConnectProcess::~ZjuConnectProcess()
{
    if (socks5HealthProxy != nullptr)
    {
        socks5HealthProxy->stop();
    }

    disconnect(zjuConnectProcess, nullptr, this, nullptr);

    if (zjuConnectProcess->state() == QProcess::NotRunning)
    {
        return;
    }

    zjuConnectProcess->terminate();
    if (!zjuConnectProcess->waitForFinished(3000))
    {
        zjuConnectProcess->kill();
        zjuConnectProcess->waitForFinished();
    }
}
