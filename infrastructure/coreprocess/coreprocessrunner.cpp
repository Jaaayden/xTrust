#include "coreprocessrunner.h"
#include "infrastructure/coreprocess/corecommandbuilder.h"
#include "infrastructure/coreprocess/consoleoutputdecoder.h"
#include "infrastructure/coreprocess/coreoutputparser.h"
#include "infrastructure/platform/privileges.h"
#include "infrastructure/storage/applicationpaths.h"
#include <qcontainerfwd.h>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTimer>

CoreProcessRunner::CoreProcessRunner(QObject *parent)
    : CoreProcess(parent)
{
    coreProcess = new QProcess(this);

    connect(coreProcess, &QProcess::readyReadStandardOutput, this, [this]()
    {
        processOutput(standardOutputBuffer, coreProcess->readAllStandardOutput());
    });

    connect(coreProcess, &QProcess::readyReadStandardError, this, [this]()
    {
        processOutput(standardErrorBuffer, coreProcess->readAllStandardError());
    });

    connect(coreProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError err)
    {
        Q_UNUSED(err);
        if (stopRequested)
        {
            return;
        }
        QString errorString = coreProcess->errorString();
        qWarning().noquote() << "退出原因：" + errorString;

        if (errorString.contains("No such file or directory") || errorString.contains("not found") || errorString.contains("找不到"))
        {
            qWarning().noquote() << "核心路径：" + coreProcess->program();
            emit error(CoreError::PROGRAM_NOT_FOUND);
        }
    });

    connect(coreProcess, &QProcess::finished, this, [this]()
    {
        processOutput(standardOutputBuffer, coreProcess->readAllStandardOutput(), true);
        processOutput(standardErrorBuffer, coreProcess->readAllStandardError(), true);
        stopRequested = false;
        authExpiredReported = false;
        connectionEstablishedReported = false;
        pendingGraphCaptchaReply = false;
        qInfo().noquote() << "退出原因：进程已结束";
        emit finished();
    });
}

void CoreProcessRunner::reportConnectionEstablished()
{
    if (!connectionEstablishedReported)
    {
        connectionEstablishedReported = true;
        emit connectionEstablished();
    }
}

void CoreProcessRunner::reportAuthExpired()
{
    if (!authExpiredReported)
    {
        authExpiredReported = true;
        qWarning().noquote()
            << QStringLiteral("检测到会话认证已过期（invalid SID），正在终止核心进程以更新连接状态");
        emit error(CoreError::AUTH_EXPIRED);
    }
}

void CoreProcessRunner::processOutput(CoreOutputBuffer &buffer, const QByteArray &data, bool flushPending)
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

void CoreProcessRunner::processOutputLines(const QList<QByteArray> &lines)
{
    if (lines.isEmpty())
    {
        return;
    }

    QStringList outputLines;
    QStringList visibleLines;
    outputLines.reserve(lines.size());
    visibleLines.reserve(lines.size());
    for (const QByteArray &line : lines)
    {
        const QString decoded = ConsoleOutputDecoder::decode(line);
        outputLines.append(decoded);
        if (!decoded.trimmed().startsWith(QLatin1String("XTRUST_EVENT ")))
        {
            visibleLines.append(decoded);
        }
    }

    if (!visibleLines.isEmpty())
    {
        emit outputRead(visibleLines.join('\n'));
    }

    for (const QString &line : outputLines)
    {
        CoreStructuredEvent structuredEvent;
        if (CoreOutputParser::tryParseEvent(line, structuredEvent))
        {
            if (structuredEvent.type == QLatin1String("ready"))
            {
                reportConnectionEstablished();
            }
            else if (structuredEvent.type == QLatin1String("health_changed"))
            {
                const QString reasonText = structuredEvent.detail.isEmpty()
                    ? structuredEvent.reason
                    : structuredEvent.detail;
                if (structuredEvent.healthy)
                {
                    qInfo().noquote() << QStringLiteral("隧道健康状态恢复：%1").arg(reasonText);
                }
                else
                {
                    qWarning().noquote() << QStringLiteral("检测到隧道异常：%1").arg(reasonText);
                }
                emit tunnelHealthChanged(structuredEvent.healthy, reasonText);
            }
            else if (structuredEvent.type == QLatin1String("auth_expired"))
            {
                reportAuthExpired();
            }
            continue;
        }

        switch (CoreOutputParser::parse(line))
        {
        case CoreOutputEvent::AskSudoPassword:
            emit askSudoPass();
            break;
        case CoreOutputEvent::GraphCaptcha:
        {
            const QString graphFile = CoreOutputParser::graphCaptchaFile(line);
            const QString resolvedFile = graphFile.isEmpty() ? currentGraphCodeFile : graphFile;
            if (!pendingGraphCaptchaReply)
            {
                pendingGraphCaptchaReply = true;
                emit graphCaptcha(resolvedFile);
            }
            break;
        }
        case CoreOutputEvent::GraphCaptchaPrompt:
            if (!pendingGraphCaptchaReply && !currentGraphCodeFile.isEmpty())
            {
                pendingGraphCaptchaReply = true;
                emit graphCaptcha(currentGraphCodeFile);
            }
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
            if (pendingGraphCaptchaReply)
            {
                break;
            }
            if (!currentGraphCodeFile.isEmpty() && QFileInfo::exists(currentGraphCodeFile))
            {
                pendingGraphCaptchaReply = true;
                emit graphCaptcha(currentGraphCodeFile);
                break;
            }
            emit randCode();
            break;
        case CoreOutputEvent::RadiusCodeWithSkipOption:
            emit radiusCode(true);
            break;
        case CoreOutputEvent::SsoCallback:
            emit ssoAuth();
            break;
        case CoreOutputEvent::ClientStarted:
            reportConnectionEstablished();
            break;
        case CoreOutputEvent::CaptchaFailed:
            emit error(CoreError::CAPTCHA_FAILED);
            break;
        case CoreOutputEvent::AccessDenied:
            emit error(CoreError::ACCESS_DENIED);
            break;
        case CoreOutputEvent::ListenFailed:
            emit error(CoreError::LISTEN_FAILED);
            break;
        case CoreOutputEvent::InvalidCredentials:
            emit error(CoreError::INVALID_DETAIL);
            break;
        case CoreOutputEvent::BruteForceBlocked:
            emit error(CoreError::BRUTE_FORCE);
            break;
        case CoreOutputEvent::LoginFailed:
            emit error(CoreError::OTHER_LOGIN_FAILED);
            break;
        case CoreOutputEvent::InteractiveError:
            emit error(CoreError::INTERACTIVE_ERROR);
            break;
        case CoreOutputEvent::AuthNotAvailable:
            emit error(CoreError::AUTH_NOT_AVAILABLE);
            break;
        case CoreOutputEvent::AuthExpired:
            reportAuthExpired();
            break;
        case CoreOutputEvent::ClientFailed:
            emit error(CoreError::CLIENT_FAILED);
            break;
        case CoreOutputEvent::CorePanic:
            emit error(CoreError::OTHER);
            break;
        case CoreOutputEvent::None:
            break;
        }
    }
}

QString CoreProcessRunner::copyCoreForAppImage(const QString &programPath)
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

void CoreProcessRunner::start(const ConnectionProfile &profile)
{
    stopRequested = false;
    authExpiredReported = false;
    connectionEstablishedReported = false;
    pendingGraphCaptchaReply = false;
    ++processGeneration;

    CoreRuntimePaths runtimePaths;

    // Both protocols can require a graph captcha. The UI chooses the response
    // format according to the active protocol.
    if (tempDir == nullptr)
    {
        tempDir = std::make_unique<QTemporaryDir>();
        tempDir->setAutoRemove(true);
    }
    runtimePaths.graphCodeFile = tempDir->filePath("graph.jpg");
    currentGraphCodeFile = runtimePaths.graphCodeFile;
    QFile::remove(currentGraphCodeFile);

    if (profile.endpoint.protocol == "atrust")
    {
        runtimePaths.clientDataFile = ApplicationPaths::clientDataFile(profile.profileId);
    }

    const ApplicationPaths::DebugArtifactPaths debugPaths =
        ApplicationPaths::createDebugArtifactFiles(
            profile.profileId,
            profile.debug.capturePcap,
            profile.debug.exportTlsKeys
        );
    runtimePaths.debugPcapFile = debugPaths.pcapFile;
    runtimePaths.debugTlsLogFile = debugPaths.tlsLogFile;

    const CoreCommand command = CoreCommandBuilder::build(profile, runtimePaths);
    qInfo().noquote() << "VPN 启动！参数：" + command.loggableCommandLine();

    if (!profile.credentials.totpSecret.isEmpty())
    {
        qInfo().noquote() << "使用了 TOTP";
    }
    if (profile.endpoint.protocol == "easyconnect"
        && !profile.credentials.certFile.isEmpty())
    {
        qInfo().noquote() << "使用了证书文件";
    }

    QString programToStart = profile.program;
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
    if (profile.tunnel.tunMode && !Privileges::isElevated())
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

    coreProcess->setProcessEnvironment(processEnvironment);
    coreProcess->start(programToStart, finalArgs);
    coreProcess->waitForStarted(5000);
    if (coreProcess->state() == QProcess::NotRunning)
    {
        emit finished();
    }
    else
    {
        emit started();
    }
}

void CoreProcessRunner::stop()
{
    if (coreProcess->state() == QProcess::NotRunning)
    {
        return;
    }

    if (!stopRequested)
    {
        stopRequested = true;
        coreProcess->closeWriteChannel();
        coreProcess->terminate();
        const quint64 generationAtStop = processGeneration;
        QTimer::singleShot(3000, this, [this, generationAtStop]()
        {
            if (processGeneration == generationAtStop
                && coreProcess != nullptr
                && coreProcess->state() != QProcess::NotRunning)
            {
                qWarning().noquote() << QStringLiteral("核心进程未能及时退出，强制终止");
                coreProcess->kill();
            }
        });
    }
    else
    {
        coreProcess->kill();
    }
}

void CoreProcessRunner::writeInput(const QByteArray &data)
{
    pendingGraphCaptchaReply = false;
    if (coreProcess->state() != QProcess::NotRunning)
    {
        coreProcess->write(data);
    }
}

CoreProcessRunner::~CoreProcessRunner()
{
    disconnect(coreProcess, nullptr, this, nullptr);

    if (coreProcess->state() == QProcess::NotRunning)
    {
        return;
    }

    coreProcess->terminate();
    if (!coreProcess->waitForFinished(3000))
    {
        coreProcess->kill();
        coreProcess->waitForFinished();
    }
}
