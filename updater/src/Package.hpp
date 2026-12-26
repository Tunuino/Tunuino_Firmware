#pragma once
#include <QByteArray>
#include <QString>

namespace updater {
struct Package {
    QString manifestPath, version, signature, error;
    QByteArray image, hash;
    bool valid() const { return error.isEmpty() && !image.isEmpty(); }
};
Package loadPackage(const QString &manifestPath);
struct Device {
    QString port, serial, error;
    bool valid() const { return error.isEmpty() && !port.isEmpty() && !serial.isEmpty(); }
};
Device parseDfuList(const QString &output);
QString validateProbe(const QString &output, const Device &device, qsizetype imageSize);
bool verifiedFlash(const QString &output);
}
