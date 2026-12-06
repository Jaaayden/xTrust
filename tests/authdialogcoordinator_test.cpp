#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDebug>
#include <QDialog>
#include <QElapsedTimer>
#include <QPointer>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QVariant>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineScript>
#include <QWidget>

#include <functional>

#include "presentation/coordinators/authdialogcoordinator.h"
#include "presentation/dialogs/graphcaptchawindow/graphcaptchawindow.h"
#include "presentation/dialogs/loginwindow/loginwindow.h"
#include "presentation/dialogs/ssologinwebview/ssologinwebview.h"

namespace
{
bool waitUntil(const std::function<bool()> &predicate, int timeoutMs = 5000)
{
    QElapsedTimer timer;
    timer.start();
    while (!predicate())
    {
        if (timer.elapsed() >= timeoutMs)
        {
            return false;
        }
        QApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(10);
    }
    return true;
}

QVariant evalMainWorldSync(QWebEnginePage *page, const QString &script)
{
    bool finished = false;
    QVariant result;
    page->runJavaScript(script, QWebEngineScript::MainWorld, [&](const QVariant &value)
    {
        result = value;
        finished = true;
    });
    waitUntil([&]() { return finished; }, 3000);
    return result;
}

bool loadHtmlAndWait(SsoLoginWebView &view, const QString &html, const QUrl &baseUrl = QUrl(QStringLiteral("https://ids.example.com/login")))
{
    bool loaded = false;
    QMetaObject::Connection conn = QObject::connect(
        view.page(),
        &QWebEnginePage::loadFinished,
        [&](bool ok)
        {
            loaded = ok;
        }
    );
    view.page()->setHtml(html, baseUrl);
    const bool ok = waitUntil([&]() { return loaded; }, 5000);
    QObject::disconnect(conn);
    return ok;
}

bool queuesAndLabelsConcurrentAuthDialogs()
{
    QTemporaryDir dir;
    QSettings vpn2Settings(dir.filePath("vpn2.ini"), QSettings::IniFormat);
    vpn2Settings.setValue("ZJUConnect/Protocol", "atrust");
    vpn2Settings.sync();

    QWidget parent;
    bool vpn2Active = true;
    AuthDialogCoordinator coordinator(
        &parent,
        [&vpn2Settings](const QString &id) -> QSettings *
        {
            return id == "vpn2" ? &vpn2Settings : nullptr;
        },
        [](const QString &id)
        {
            return id.isEmpty() ? QStringLiteral("默认") : id;
        },
        [&vpn2Active](const QString &id)
        {
            return id == "vpn2" ? vpn2Active : true;
        }
    );

    coordinator.requestLogin("", "alice", "pw");
    coordinator.requestGraphCaptcha("vpn2", dir.filePath("missing.jpg"));
    QApplication::processEvents();

    LoginWindow *loginDialog = parent.findChild<LoginWindow *>();
    GraphCaptchaWindow *captchaDialog = parent.findChild<GraphCaptchaWindow *>();
    if (loginDialog == nullptr || captchaDialog != nullptr)
    {
        qCritical() << "second dialog should wait while first is active";
        return false;
    }
    if (!loginDialog->windowTitle().contains("[默认]"))
    {
        qCritical() << "first dialog missing profile label:" << loginDialog->windowTitle();
        return false;
    }

    loginDialog->reject();
    QApplication::processEvents();
    QApplication::processEvents();

    captchaDialog = parent.findChild<GraphCaptchaWindow *>();
    if (captchaDialog == nullptr)
    {
        qCritical() << "queued captcha dialog did not open after first closed";
        return false;
    }
    if (!captchaDialog->windowTitle().contains("[vpn2]"))
    {
        qCritical() << "captcha dialog missing profile label:" << captchaDialog->windowTitle();
        return false;
    }

    int cancelledCount = 0;
    QObject::connect(&coordinator, &AuthDialogCoordinator::interactiveInputCancelled,
                     [&](const QString &) { ++cancelledCount; });

    vpn2Active = false;
    coordinator.cancelPendingForProfile("vpn2");
    QApplication::processEvents();
    QApplication::processEvents();

    if (parent.findChild<GraphCaptchaWindow *>() != nullptr || cancelledCount != 0)
    {
        qCritical() << "cancelPendingForProfile did not silently close active dialog";
        return false;
    }
    return true;
}

bool propagatesSsoAutoLoginConfigAndSilentMode()
{
    QTemporaryDir dir;
    QSettings ssoSettings(dir.filePath("sso.ini"), QSettings::IniFormat);
    ssoSettings.setValue("ZJUConnect/Protocol", "atrust");
    ssoSettings.setValue("ZJUConnect/AuthType", "cas");
    ssoSettings.setValue("ZJUConnect/ServerAddress", "127.0.0.1");
    ssoSettings.setValue("ZJUConnect/ServerPort", 1);
    ssoSettings.setValue("ZJUConnect/LoginURL", "about:blank");
    ssoSettings.setValue("Credential/Username", "stu01");
    ssoSettings.setValue(
        "Credential/Password",
        QString(QStringLiteral("p@ss\"</script>'\\").toUtf8().toBase64())
    );
    ssoSettings.setValue("ZJUConnect/SsoAutoLogin", true);
    ssoSettings.setValue("ZJUConnect/SsoSilentAutoLogin", true);
    ssoSettings.sync();

    QWidget parent;
    AuthDialogCoordinator coordinator(
        &parent,
        [&ssoSettings](const QString &id) -> QSettings *
        {
            return id == "sso" ? &ssoSettings : nullptr;
        },
        [](const QString &id) { return id; },
        [](const QString &) { return true; }
    );

    coordinator.requestSsoLogin("sso");
    QApplication::processEvents();

    QPointer<SsoLoginWebView> webView = parent.findChild<SsoLoginWebView *>();
    if (webView == nullptr)
    {
        qCritical() << "SsoLoginWebView was not created";
        return false;
    }

    if (webView->profile() == nullptr
        || webView->profile()->persistentCookiesPolicy() != QWebEngineProfile::ForcePersistentCookies)
    {
        qCritical() << "persistent cookies policy is not ForcePersistentCookies";
        return false;
    }

    if (!webView->isAutoLoginEnabled()
        || !webView->isSilentAutoLoginEnabled()
        || webView->autoLoginUsername() != QLatin1String("stu01")
        || !webView->isRememberCredentialsChecked()
        || webView->isVisible()
        || !webView->isSilentFallbackTimerActive())
    {
        qCritical() << "SSO auto-login config or silent mode state mismatch";
        return false;
    }

    coordinator.cancelPendingForProfile("sso");
    if (!waitUntil([&]() { return webView.isNull(); }, 2000))
    {
        qCritical() << "cancelPendingForProfile did not destroy hidden silent SsoLoginWebView";
        return false;
    }

    ssoSettings.setValue("ZJUConnect/SsoSilentAutoLogin", false);
    ssoSettings.sync();
    coordinator.requestSsoLogin("sso");
    QApplication::processEvents();

    webView = parent.findChild<SsoLoginWebView *>();
    if (webView == nullptr || !webView->isVisible() || webView->isSilentFallbackTimerActive())
    {
        qCritical() << "non-silent SSO dialog should show immediately without fallback timer";
        return false;
    }

    coordinator.cancelPendingForProfile("sso");
    if (!waitUntil([&]() { return webView.isNull(); }, 2000))
    {
        qCritical() << "cancelPendingForProfile did not destroy visible SsoLoginWebView";
        return false;
    }
    return true;
}

bool persistsCapturedCredentialsOnCallback()
{
    QTemporaryDir dir;
    QSettings ssoSettings(dir.filePath("sso_capture.ini"), QSettings::IniFormat);
    ssoSettings.setValue("ZJUConnect/Protocol", "atrust");
    ssoSettings.setValue("ZJUConnect/AuthType", "cas");
    ssoSettings.setValue("ZJUConnect/ServerAddress", "vpn.example.com");
    ssoSettings.setValue("ZJUConnect/ServerPort", 443);
    ssoSettings.setValue("ZJUConnect/LoginURL", "about:blank");
    ssoSettings.setValue("ZJUConnect/SsoAutoLogin", false);
    ssoSettings.setValue("ZJUConnect/SsoSilentAutoLogin", false);
    ssoSettings.sync();

    QWidget parent;
    AuthDialogCoordinator coordinator(
        &parent,
        [&ssoSettings](const QString &id) -> QSettings *
        {
            return id == "sso" ? &ssoSettings : nullptr;
        },
        [](const QString &id) { return id; },
        [](const QString &) { return true; }
    );

    QByteArray submittedUrl;
    QObject::connect(&coordinator, &AuthDialogCoordinator::interactiveInputSubmitted,
                     [&](const QString &id, const QByteArray &input)
                     {
                         if (id == "sso")
                         {
                             submittedUrl = input;
                         }
                     });

    coordinator.requestSsoLogin("sso");
    QApplication::processEvents();

    QPointer<SsoLoginWebView> webView = parent.findChild<SsoLoginWebView *>();
    if (webView == nullptr)
    {
        qCritical() << "SsoLoginWebView missing for capture test";
        return false;
    }

    auto *rememberBox = webView->findChild<QCheckBox *>("rememberCredentialsCheckBox");
    if (rememberBox == nullptr || rememberBox->isChecked())
    {
        qCritical() << "rememberCredentialsCheckBox missing or unexpectedly checked";
        return false;
    }

    rememberBox->setChecked(true);

    const QString loginHtml = QStringLiteral(R"HTML(
<!DOCTYPE html>
<html>
<body>
  <form id="f" onsubmit="event.preventDefault(); window.location.replace('https://vpn.example.com/passport/v1/public/casLogin?ticket=ST-999');">
    <input id="u" type="text" name="username" />
    <input id="p" type="password" name="password" />
    <button id="btn" type="submit">登录</button>
  </form>
</body>
</html>
)HTML");

    if (!loadHtmlAndWait(*webView, loginHtml))
    {
        qCritical() << "Failed to load login HTML for capture test";
        return false;
    }

    // Wait briefly for QWebChannel handshake inside ApplicationWorld
    waitUntil([]() { return false; }, 120);

    evalMainWorldSync(webView->page(), QStringLiteral(R"JS(
        const u = document.getElementById('u');
        const p = document.getElementById('p');
        u.value = 'manual_user';
        u.dispatchEvent(new Event('input', { bubbles: true }));
        p.value = 'manual_p@ss!';
        p.dispatchEvent(new Event('input', { bubbles: true }));
        document.getElementById('btn').click();
    )JS"));

    if (!waitUntil([&]() { return webView.isNull() && !submittedUrl.isEmpty(); }, 5000))
    {
        qCritical() << "Manual login callback did not complete and close SsoLoginWebView";
        return false;
    }

    const QString persistedPass = QString::fromUtf8(
        QByteArray::fromBase64(ssoSettings.value("Credential/Password").toString().toUtf8())
    );
    if (ssoSettings.value("Credential/Username").toString() != QLatin1String("manual_user")
        || persistedPass != QLatin1String("manual_p@ss!")
        || !ssoSettings.value("ZJUConnect/SsoAutoLogin").toBool()
        || !submittedUrl.contains("ticket=ST-999"))
    {
        qCritical() << "Captured credentials were not persisted properly:"
                    << ssoSettings.value("Credential/Username")
                    << persistedPass
                    << ssoSettings.value("ZJUConnect/SsoAutoLogin")
                    << submittedUrl;
        return false;
    }

    // Verify unchecked rememberCredentialsCheckBox does NOT overwrite saved credentials
    ssoSettings.setValue("ZJUConnect/SsoAutoLogin", false);
    ssoSettings.sync();
    submittedUrl.clear();
    coordinator.requestSsoLogin("sso");
    QApplication::processEvents();
    webView = parent.findChild<SsoLoginWebView *>();
    if (webView == nullptr)
    {
        qCritical() << "Second SsoLoginWebView missing";
        return false;
    }
    webView->setRememberCredentialsChecked(false);
    if (!loadHtmlAndWait(*webView, loginHtml))
    {
        qCritical() << "Failed to load second login HTML";
        return false;
    }
    waitUntil([]() { return false; }, 120);
    evalMainWorldSync(webView->page(), QStringLiteral(R"JS(
        const u = document.getElementById('u');
        const p = document.getElementById('p');
        u.value = 'other_user';
        u.dispatchEvent(new Event('input', { bubbles: true }));
        p.value = 'other_pw';
        p.dispatchEvent(new Event('input', { bubbles: true }));
        document.getElementById('btn').click();
    )JS"));

    if (!waitUntil([&]() { return webView.isNull() && !submittedUrl.isEmpty(); }, 5000))
    {
        qCritical() << "Second manual login callback did not complete";
        return false;
    }
    if (ssoSettings.value("Credential/Username").toString() != QLatin1String("manual_user")
        || ssoSettings.value("ZJUConnect/SsoAutoLogin").toBool())
    {
        qCritical() << "Credentials should not be persisted when checkbox is unchecked";
        return false;
    }
    return true;
}

bool buildsSafeJsonEncodedAutoFillScriptAndExecutesGuards()
{
    const QString trickyUser = QStringLiteral("alice\"; alert(1); //'\\");
    const QString trickyPass = QStringLiteral("p'</script>\\\"\u2028secret");
    const QString script = SsoLoginWebView::buildAutoLoginScript(
        trickyUser + QStringLiteral("\n"),
        trickyPass,
        true,
        true,
        true
    );
    if (script.contains(QStringLiteral("</script>"))
        || !script.contains(QStringLiteral("\\u003c/script>"))
        || !script.contains(QStringLiteral("\\u2028"))
        || script.contains(QStringLiteral("\"alice\";")))
    {
        qCritical() << "buildAutoLoginScript did not safely JSON-encode special characters";
        return false;
    }

    // 1. Happy path + hidden distraction inputs + SPA event compatibility + max 1 auto-submit guard
    {
        SsoLoginWebView view(nullptr, QStringLiteral("test_happy"));
        view.setAttribute(Qt::WA_DeleteOnClose, false);
        view.setCallbackServerUrl(QUrl(QStringLiteral("https://vpn.example.com")));
        view.setAutoLoginConfig(trickyUser, trickyPass, true, true);
        view.startLogin();

        const QString happyHtml = QStringLiteral(R"HTML(
<!DOCTYPE html>
<html>
<body>
  <div style="display:none">
    <div id="hiddenErr">用户名或密码错误</div>
    <input id="hiddenCaptcha" placeholder="验证码" />
  </div>
  <form id="loginForm" onsubmit="event.preventDefault(); window.__submitCount = (window.__submitCount || 0) + 1;">
    <input id="searchBox" type="search" />
    <input id="fakeUserHidden" type="text" style="display:none" />
    <input id="user" type="text" />
    <input id="vcodeField" type="text" placeholder="验证码" style="display:none" />
    <input id="pass" type="password" />
    <button id="loginBtn" type="submit">登录</button>
  </form>
  <script>
    window.__inputEvents = 0;
    window.__changeEvents = 0;
    for (const id of ['user', 'pass']) {
      const el = document.getElementById(id);
      el.addEventListener('input', () => { window.__inputEvents++; });
      el.addEventListener('change', () => { window.__changeEvents++; });
    }
  </script>
</body>
</html>
)HTML");
        if (!loadHtmlAndWait(view, happyHtml))
        {
            qCritical() << "Failed to load happyHtml";
            return false;
        }

        const bool submitted = waitUntil([&]()
        {
            return view.hasAutoSubmittedOnce()
                && evalMainWorldSync(view.page(), QStringLiteral("window.__submitCount || 0")).toInt() == 1;
        }, 4000);
        if (!submitted)
        {
            qCritical() << "Auto-fill/auto-submit did not trigger on happy path";
            return false;
        }

        const QString filledUser = evalMainWorldSync(view.page(), QStringLiteral("document.getElementById('user').value")).toString();
        const QString filledPass = evalMainWorldSync(view.page(), QStringLiteral("document.getElementById('pass').value")).toString();
        const int inputEvents = evalMainWorldSync(view.page(), QStringLiteral("window.__inputEvents")).toInt();
        const int changeEvents = evalMainWorldSync(view.page(), QStringLiteral("window.__changeEvents")).toInt();
        if (filledUser != trickyUser || filledPass != trickyPass || inputEvents < 2 || changeEvents < 2)
        {
            qCritical() << "Filled values or dispatched events mismatch:" << filledUser << inputEvents << changeEvents;
            return false;
        }

        // Second page load in the same dialog session MUST NOT auto-submit again and MUST reveal dialog
        if (!loadHtmlAndWait(view, happyHtml))
        {
            qCritical() << "Failed to reload happyHtml for second-submit guard";
            return false;
        }
        const bool revealedOnSecondLoad = waitUntil([&]() { return view.isVisible(); }, 3000);
        const int secondSubmitCount = evalMainWorldSync(view.page(), QStringLiteral("window.__submitCount || 0")).toInt();
        if (!revealedOnSecondLoad || secondSubmitCount != 0)
        {
            qCritical() << "Second load was not blocked/revealed:" << revealedOnSecondLoad << secondSubmitCount;
            return false;
        }
    }

    // 2. SPA delayed render (MutationObserver ~2s)
    {
        SsoLoginWebView view(nullptr, QStringLiteral("test_spa"));
        view.setAttribute(Qt::WA_DeleteOnClose, false);
        view.setAutoLoginConfig(QStringLiteral("spa_user"), QStringLiteral("spa_pass"), true, true);
        view.startLogin();

        const QString spaHtml = QStringLiteral(R"HTML(
<!DOCTYPE html>
<html>
<body>
  <div id="app">Loading...</div>
  <script>
    setTimeout(function() {
      document.getElementById('app').innerHTML =
        '<input id="u" type="text"><input id="p" type="password"><button id="b" onclick="window.__spaSubmitted = true;">Sign In</button>';
    }, 180);
  </script>
</body>
</html>
)HTML");
        if (!loadHtmlAndWait(view, spaHtml))
        {
            qCritical() << "Failed to load spaHtml";
            return false;
        }
        const bool spaDone = waitUntil([&]()
        {
            return view.hasAutoSubmittedOnce()
                && evalMainWorldSync(view.page(), QStringLiteral("window.__spaSubmitted === true")).toBool();
        }, 4000);
        if (!spaDone)
        {
            qCritical() << "SPA delayed MutationObserver auto-login failed";
            return false;
        }
    }

    // 3. Captcha guard stops auto-submit and reveals dialog
    {
        SsoLoginWebView view(nullptr, QStringLiteral("test_captcha"));
        view.setAttribute(Qt::WA_DeleteOnClose, false);
        view.setAutoLoginConfig(QStringLiteral("u"), QStringLiteral("p"), true, true);
        view.startLogin();

        const QString captchaHtml = QStringLiteral(R"HTML(
<!DOCTYPE html>
<html>
<body>
  <form onsubmit="event.preventDefault(); window.__submitted = true;">
    <input type="text" />
    <input type="password" />
    <input id="captcha" type="text" placeholder="请输入验证码" />
    <button type="submit">登录</button>
  </form>
</body>
</html>
)HTML");
        if (!loadHtmlAndWait(view, captchaHtml))
        {
            qCritical() << "Failed to load captchaHtml";
            return false;
        }
        if (!waitUntil([&]() { return view.isVisible(); }, 3000)
            || view.hasAutoSubmittedOnce()
            || evalMainWorldSync(view.page(), QStringLiteral("window.__submitted === true")).toBool())
        {
            qCritical() << "Captcha guard failed to block auto-submit and reveal dialog";
            return false;
        }
    }

    // 4. Error prompt guard stops auto-submit and reveals dialog
    {
        SsoLoginWebView view(nullptr, QStringLiteral("test_error"));
        view.setAttribute(Qt::WA_DeleteOnClose, false);
        view.setAutoLoginConfig(QStringLiteral("u"), QStringLiteral("p"), true, true);
        view.startLogin();

        const QString errorHtml = QStringLiteral(R"HTML(
<!DOCTYPE html>
<html>
<body>
  <div class="alert">用户名或密码错误</div>
  <form onsubmit="event.preventDefault(); window.__submitted = true;">
    <input type="text" />
    <input type="password" />
    <button type="submit">登录</button>
  </form>
</body>
</html>
)HTML");
        if (!loadHtmlAndWait(view, errorHtml))
        {
            qCritical() << "Failed to load errorHtml";
            return false;
        }
        if (!waitUntil([&]() { return view.isVisible(); }, 3000)
            || view.hasAutoSubmittedOnce())
        {
            qCritical() << "Error guard failed to block auto-submit and reveal dialog";
            return false;
        }
    }

    // 5. Silent fallback timer reveals dialog when no callback occurs
    {
        SsoLoginWebView view(nullptr, QStringLiteral("test_timeout"));
        view.setAttribute(Qt::WA_DeleteOnClose, false);
        view.setSilentFallbackTimeoutMs(120);
        view.setAutoLoginConfig(QStringLiteral("u"), QStringLiteral("p"), true, true);
        view.startLogin();

        if (view.isVisible())
        {
            qCritical() << "Dialog should start hidden in silent mode";
            return false;
        }
        if (!waitUntil([&]() { return view.isVisible(); }, 2000))
        {
            qCritical() << "Silent fallback timer did not reveal dialog";
            return false;
        }
    }

    return true;
}
} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    const bool ok = queuesAndLabelsConcurrentAuthDialogs()
        && propagatesSsoAutoLoginConfigAndSilentMode()
        && persistsCapturedCredentialsOnCallback()
        && buildsSafeJsonEncodedAutoFillScriptAndExecutesGuards();
    return ok ? 0 : 1;
}
