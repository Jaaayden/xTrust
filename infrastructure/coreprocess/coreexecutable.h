#ifndef COREEXECUTABLE_H
#define COREEXECUTABLE_H

#include <QByteArray>
#include <QString>

class QObject;

namespace CoreExecutable
{
QString path();
QString parseVersionOutput(const QByteArray &stdOut, const QByteArray &stdErr);
QString version(QObject *parent);
}

#endif // COREEXECUTABLE_H
