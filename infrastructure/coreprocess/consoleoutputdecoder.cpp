#include "consoleoutputdecoder.h"

#include <QStringDecoder>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace
{
bool tryDecodeCodePage(UINT codePage, const QByteArray &bytes, QString &out)
{
    if (bytes.isEmpty())
    {
        out.clear();
        return true;
    }

    const int wideLength = MultiByteToWideChar(
        codePage,
        MB_ERR_INVALID_CHARS,
        bytes.constData(),
        static_cast<int>(bytes.size()),
        nullptr,
        0
    );
    if (wideLength <= 0)
    {
        return false;
    }

    QString decoded(wideLength, Qt::Uninitialized);
    const int converted = MultiByteToWideChar(
        codePage,
        MB_ERR_INVALID_CHARS,
        bytes.constData(),
        static_cast<int>(bytes.size()),
        reinterpret_cast<LPWSTR>(decoded.data()),
        wideLength
    );
    if (converted <= 0)
    {
        return false;
    }

    out = decoded;
    return true;
}
} // namespace
#endif

QString ConsoleOutputDecoder::decode(const QByteArray &bytes)
{
    if (bytes.isEmpty())
    {
        return {};
    }

    QStringDecoder utf8Decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    const QString utf8Text = utf8Decoder(bytes);
    if (!utf8Decoder.hasError())
    {
        return utf8Text;
    }

#ifdef Q_OS_WIN
    QString gbkText;
    if (tryDecodeCodePage(936, bytes, gbkText))
    {
        return gbkText;
    }
#endif

    return QString::fromLocal8Bit(bytes);
}
