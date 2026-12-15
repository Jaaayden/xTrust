#include <QCoreApplication>
#include <QDebug>
#include <QList>

#include "infrastructure/coreprocess/coreoutputparser.h"

namespace
{
struct ParserCase
{
    const char *output;
    CoreOutputEvent expected;
};

bool recognizesCoreProtocol()
{
    const QList<ParserCase> cases{
        {"SUDO_ASK_PASS", CoreOutputEvent::AskSudoPassword},
        {"Graph check code saved to /tmp/graph.jpg", CoreOutputEvent::GraphCaptcha},
        {"Please enter the graph check code JSON: ", CoreOutputEvent::GraphCaptchaPrompt},
        {"Please enter the SMS verification code: ", CoreOutputEvent::SmsCodeWithSkipOption},
        {"Please enter your SMS code:", CoreOutputEvent::SmsCode},
        {"Please enter your TOTP code:", CoreOutputEvent::TotpCode},
        {"Please enter the TOTP token: ", CoreOutputEvent::TotpCode},
        {"Please enter the callback url:", CoreOutputEvent::SsoCallback},
        {"Please enter the callback URL: ", CoreOutputEvent::SsoCallback},
        {"VPN client started", CoreOutputEvent::ClientStarted},
        {"graph check code still required after second login attempt", CoreOutputEvent::CaptchaFailed},
        {"captcha verification failed after 5 attempts", CoreOutputEvent::CaptchaFailed},
        {"Access is denied.", CoreOutputEvent::AccessDenied},
        {"listen failed on 127.0.0.1", CoreOutputEvent::ListenFailed},
        {"Invalid username or password!", CoreOutputEvent::InvalidCredentials},
        {"ticket is empty", CoreOutputEvent::InvalidCredentials},
        {"You are trying brute-force login on this IP address.", CoreOutputEvent::BruteForceBlocked},
        {"Login failed", CoreOutputEvent::LoginFailed},
        {"too many login failures", CoreOutputEvent::LoginFailed},
        {"unexpected newline", CoreOutputEvent::InteractiveError},
        {"auth type/login domain combination not found", CoreOutputEvent::AuthNotAvailable},
        {"invalid SID", CoreOutputEvent::AuthExpired},
        {"l3-tunnel tunnel auth failed:", CoreOutputEvent::AuthExpired},
        {"aTrust session maintenance failed: invalid session", CoreOutputEvent::AuthExpired},
        {"client setup error", CoreOutputEvent::ClientFailed},
        {"panic: runtime error", CoreOutputEvent::CorePanic},
        {"ordinary core output", CoreOutputEvent::None},
    };

    for (const ParserCase &testCase : cases)
    {
        const CoreOutputEvent actual = CoreOutputParser::parse(QString::fromUtf8(testCase.output));
        if (actual != testCase.expected)
        {
            qCritical() << "recognizesCoreProtocol failed for" << testCase.output
                        << "expected" << static_cast<int>(testCase.expected)
                        << "actual" << static_cast<int>(actual);
            return false;
        }
    }
    return true;
}

bool preservesExistingFirstMatchPrecedence()
{
    const QString combinedOutput = "Please enter your TOTP code:\npanic: later line";
    const CoreOutputEvent actual = CoreOutputParser::parse(combinedOutput);
    if (actual != CoreOutputEvent::TotpCode)
    {
        qCritical() << "preservesExistingFirstMatchPrecedence failed";
        return false;
    }
    return true;
}

bool recognizesInteractivePromptsBeforeNewline()
{
    const QList<QByteArray> prompts{
        "SUDO_ASK_PASS",
        "Please enter the graph check code JSON:",
        "Please enter the SMS verification code: ",
        "Please enter your SMS code:",
        "Please enter your TOTP code:",
        "Please enter the TOTP token:",
        "Please enter rand code:",
        "Please enter the callback url:",
        "Please enter the callback URL:",
    };
    for (const QByteArray &prompt : prompts)
    {
        if (!CoreOutputParser::hasInteractivePrompt("prefix " + prompt))
        {
            qCritical() << "recognizesInteractivePromptsBeforeNewline failed for" << prompt;
            return false;
        }
    }

    return !CoreOutputParser::hasInteractivePrompt("ordinary partial output");
}

bool extractsGraphCaptchaFileFromCoreOutput()
{
    return CoreOutputParser::graphCaptchaFile(
               "2026/08/02 Graph check code saved to C:\\Users\\alice\\graph_code.jpg"
           ) == "C:\\Users\\alice\\graph_code.jpg"
        && CoreOutputParser::graphCaptchaFile("ordinary output").isEmpty();
}

bool parsesStructuredEvents()
{
    CoreStructuredEvent readyEvent;
    if (!CoreOutputParser::tryParseEvent(
            QStringLiteral(R"(XTRUST_EVENT {"type":"ready","protocol":"atrust","ip":"10.100.12.11","version":"v1.0.0"})"),
            readyEvent)
        || readyEvent.type != QLatin1String("ready"))
    {
        qCritical() << "parsesStructuredEvents failed on ready event";
        return false;
    }

    CoreStructuredEvent healthEvent;
    if (!CoreOutputParser::tryParseEvent(
            QStringLiteral(R"(XTRUST_EVENT {"type":"health_changed","healthy":false,"state":"degraded","reason":"keepalive_failed","detail":"timeout","consecutive_failures":2})"),
            healthEvent)
        || healthEvent.type != QLatin1String("health_changed")
        || healthEvent.healthy
        || healthEvent.state != QLatin1String("degraded")
        || healthEvent.reason != QLatin1String("keepalive_failed")
        || healthEvent.detail != QLatin1String("timeout")
        || healthEvent.consecutiveFailures != 2)
    {
        qCritical() << "parsesStructuredEvents failed on health_changed event";
        return false;
    }

    CoreStructuredEvent authEvent;
    if (!CoreOutputParser::tryParseEvent(
            QStringLiteral(R"(XTRUST_EVENT {"type":"auth_expired","detail":"session invalid"})"),
            authEvent)
        || authEvent.type != QLatin1String("auth_expired")
        || authEvent.detail != QLatin1String("session invalid"))
    {
        qCritical() << "parsesStructuredEvents failed on auth_expired event";
        return false;
    }

    CoreStructuredEvent ignored;
    if (CoreOutputParser::tryParseEvent(QStringLiteral("ordinary log line"), ignored)
        || CoreOutputParser::tryParseEvent(QStringLiteral("XTRUST_EVENT {not-json"), ignored)
        || CoreOutputParser::tryParseEvent(QStringLiteral(R"(XTRUST_EVENT {"healthy":true})"), ignored))
    {
        qCritical() << "parsesStructuredEvents accepted invalid event line";
        return false;
    }
    return true;
}
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    return recognizesCoreProtocol()
               && preservesExistingFirstMatchPrecedence()
               && recognizesInteractivePromptsBeforeNewline()
               && extractsGraphCaptchaFileFromCoreOutput()
               && parsesStructuredEvents()
           ? 0
           : 1;
}
