#ifndef COREOUTPUTPARSER_H
#define COREOUTPUTPARSER_H

#include <QByteArray>
#include <QString>
#include <QtGlobal>

enum class CoreOutputEvent
{
    None,
    AskSudoPassword,
    GraphCaptcha,
    GraphCaptchaPrompt,
    SmsCodeWithSkipOption,
    SmsCode,
    TotpCode,
    RandCode,
    RadiusCodeWithSkipOption,
    SsoCallback,
    ClientStarted,
    CaptchaFailed,
    AccessDenied,
    ListenFailed,
    InvalidCredentials,
    BruteForceBlocked,
    LoginFailed,
    InteractiveError,
    AuthNotAvailable,
    AuthExpired,
    ClientFailed,
    CorePanic,
};

struct CoreStructuredEvent
{
    QString type;
    bool healthy = false;
    QString state;
    QString reason;
    QString detail;
    QString node;
    qint64 scoreMs = -1;
    bool preserved = false;
    int consecutiveFailures = 0;
};

class CoreOutputParser
{
public:
    static CoreOutputEvent parse(const QString &output);

    static bool tryParseEvent(const QString &line, CoreStructuredEvent &outEvent);

    static bool hasInteractivePrompt(const QByteArray &output);

    static QString graphCaptchaFile(const QString &output);
};

#endif // COREOUTPUTPARSER_H
