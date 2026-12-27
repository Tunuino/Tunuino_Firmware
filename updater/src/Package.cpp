#include "Package.hpp"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QtEndian>

namespace updater {
namespace {
constexpr qint64 maxImage = 2 * 1024 * 1024;
QByteArray readLimited(const QString &path, qint64 limit) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() <= 0 || f.size() > limit) return {};
    const auto data = f.read(limit + 1);
    return data.size() == f.size() && data.size() <= limit ? data : QByteArray{};
}
QByteArray sha(const QByteArray &data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}
bool matches(const QString &s, const QString &pattern) {
    return QRegularExpression(pattern).match(s).hasMatch();
}
QString capture(const QString &s, const QString &pattern) {
    return QRegularExpression(pattern, QRegularExpression::CaseInsensitiveOption |
                                     QRegularExpression::MultilineOption).match(s).captured(1).trimmed();
}
QString clean(QString s) {
    return s.remove(QRegularExpression(QStringLiteral("\\x1b\\[[0-?]*[ -/]*[@-~]")));
}
bool errorOutput(const QString &out) {
    return matches(out, QStringLiteral("(?im)^\\s*(?:Error\\s*:|Fatal\\s*:|.*verification.*(?:failed|error))"));
}

bool validFlashVector(const QByteArray &image) {
    if (image.size() < 8) return false;
    const auto *bytes = reinterpret_cast<const uchar *>(image.constData());
    const auto sp = qFromLittleEndian<quint32>(bytes);
    const auto pc = qFromLittleEndian<quint32>(bytes + 4);
    const bool ram = (sp >= 0x20000000u && sp <= 0x20040000u) ||
                     (sp >= 0x10000000u && sp <= 0x10010000u);
    const auto reset = pc & ~1u;
    return ram && !(sp & 3u) && (pc & 1u) &&
           reset >= flashBaseAddress + 8 &&
           reset - flashBaseAddress < static_cast<quint32>(image.size());
}
}

Package loadFirmware(const QString &path) {
    const QFileInfo file(path);
    if (file.fileName().compare(QStringLiteral("BUILD-INFO.json"), Qt::CaseInsensitive) == 0)
        return loadPackage(path);

    Package p;
    p.sourcePath = file.absoluteFilePath();
    if (file.suffix().compare(QStringLiteral("bin"), Qt::CaseInsensitive) != 0) {
        p.error = "Select a firmware .bin file or a BUILD-INFO.json manifest.";
        return p;
    }

    p.image = readLimited(p.sourcePath, maxImage);
    if (p.image.isEmpty()) {
        p.error = "The firmware file is unreadable, empty or larger than 2 MiB.";
    } else if (!validFlashVector(p.image)) {
        p.error = "The BIN does not have a plausible STM32 boot vector for the internal flash base (0x08000000).";
        p.image.clear();
    } else {
        p.hash = sha(p.image);
    }
    return p;
}

Package loadPackage(const QString &manifestPath) {
    Package p; p.sourcePath = QFileInfo(manifestPath).absoluteFilePath();
    auto fail = [&](const QString &reason) { p.error = reason; p.image.clear(); return p; };
    const auto doc = QJsonDocument::fromJson(readLimited(p.sourcePath, 65536));
    if (!doc.isObject()) return fail("Invalid or missing BUILD-INFO.json.");
    const auto m = doc.object();
    if (m.value("product").toString() != "Tunuino" ||
        m.value("board").toString() != "proteus_f4" ||
        m.value("target").toString() != "ARCH_STM32F4" ||
        m.value("image").toString() != "upstream deliver/rusefi.bin (includes OpenBLT for Proteus F4)")
        return fail("This manifest does not describe a supported full firmware image.");
    p.version = m.value("package_version").toString();
    p.signature = m.value("signature").toString();
    if (!matches(p.version, "^[0-9]+\\.[0-9]+\\.[0-9]+(?:-[A-Za-z0-9.-]+)?$") ||
        !matches(p.signature, "^Tunuino [^\\s]+\\.proteus_f4\\.[0-9]+$"))
        return fail("Invalid firmware version or ECU signature.");
    const QDir dir(QFileInfo(p.sourcePath).absolutePath());
    const auto files = m.value("files").toObject();
    const QString binName = "Tunuino_Proteus_F4.bin", iniName = "Tunuino_Proteus_F4.ini";
    p.image = readLimited(dir.filePath(binName), maxImage);
    const auto ini = readLimited(dir.filePath(iniName), 16 * 1024 * 1024);
    if (p.image.size() < 32768 || ini.isEmpty())
        return fail("Firmware binary or matched INI is missing or has an invalid size.");
    auto fileMatches = [&](const QString &name, const QByteArray &data) {
        const auto f = files.value(name).toObject();
        return f.value("bytes").toDouble(-1) == static_cast<double>(data.size()) &&
               f.value("sha256").toString().toLatin1() == sha(data);
    };
    if (!fileMatches(binName, p.image) || !fileMatches(iniName, ini))
        return fail("Package integrity check failed (SHA-256 or file length).");
    const auto sig = p.signature.toLatin1();
    auto signatures = QRegularExpression("(?im)^\\s*signature\\s*=\\s*\"([^\"\\r\\n]+)\"\\s*(?:;[^\\r\\n]*)?$").globalMatch(QString::fromLatin1(ini));
    if (!signatures.hasNext() || signatures.next().captured(1) != p.signature || signatures.hasNext() ||
        !p.image.contains(sig + QByteArray(1, '\0')))
        return fail("Firmware and ECU definition signatures do not match.");
    if (!validFlashVector(p.image))
        return fail("The image does not have a plausible full-flash boot vector.");
    p.hash = sha(p.image);
    return p;
}

Device parseDfuList(const QString &raw) {
    Device d;
    const auto out = clean(raw);
    const auto count = capture(out, "^[ \\t]*Total number of available STM32 devices? in DFU mode[ \\t]*:[ \\t]*(\\d+)[ \\t]*\\r?$");
    if (count != "1" || errorOutput(out)) {
        d.error = count.toInt() > 1 ? "Disconnect all other DFU devices." : "No single STM32 bootloader detected. Enter DFU mode.";
        return d;
    }
    d.port = capture(out, "^[ \\t]*Device Index[ \\t]*:[ \\t]*(USB[0-9]+)[ \\t]*\\r?$").toLower();
    d.serial = capture(out, "^[ \\t]*Serial number[ \\t]*:[ \\t]*([A-Za-z0-9]+)[ \\t]*\\r?$");
    const auto id = capture(out, "^[ \\t]*Device ID[ \\t]*:[ \\t]*(0x[0-9a-f]+)[ \\t]*\\r?$");
    if (d.port.isEmpty() || d.serial.isEmpty()) d.error = "Unable to identify a unique DFU device.";
    else if (!id.isEmpty() && id.toUInt(nullptr, 16) != 0x419) d.error = "This is not the supported STM32F42x/F43x device family.";
    return d;
}

QString validateProbe(const QString &raw, const Device &d, qsizetype imageSize) {
    const auto out = clean(raw);
    if (!d.valid() || errorOutput(out)) return "DFU connection failed.";
    const auto id = capture(out, "^[ \\t]*Device ID[ \\t]*:[ \\t]*(0x[0-9a-f]+)[ \\t]*\\r?$");
    if (id.isEmpty() || id.toUInt(nullptr, 16) != 0x419) return "Unsupported or unconfirmed MCU family.";
    const auto serial = capture(out, "^[ \\t]*(?:Serial number|SN)[ \\t]*:[ \\t]*([A-Za-z0-9]+)[ \\t]*\\r?$");
    if (serial.isEmpty() || serial.compare(d.serial, Qt::CaseInsensitive) != 0) return "DFU device changed or serial number could not be confirmed.";
    auto size = QRegularExpression("(?im)^[ \\t]*(?:Device[ \\t]+)?flash[ \\t]+size[ \\t]*:[ \\t]*(\\d+)[ \\t]*([KMG])?\\s*(?:bytes?|B)\\b").match(out);
    if (!size.hasMatch()) return "Unable to confirm the MCU flash capacity.";
    qint64 bytes = size.captured(1).toLongLong();
    const auto unit = size.captured(2).toUpper();
    if (unit == "K") bytes *= 1024;
    else if (unit == "M") bytes *= 1024 * 1024;
    else if (unit == "G") return "Invalid MCU flash capacity.";
    if (bytes != maxImage || imageSize > bytes) return "Unexpected MCU flash capacity.";
    return {};
}

bool verifiedFlash(const QString &raw) {
    const auto out = clean(raw);
    return !errorOutput(out) &&
           matches(out, "(?im)^\\s*(?:Download verified successfully|Verification (?:successful|succeeded)|Data verified successfully)\\s*[.!]?\\s*$");
}

bool confirmedErase(const QString &raw) {
    const auto out = clean(raw);
    return !errorOutput(out) &&
           !matches(out, "(?im)^[ \\t]*.*erase[^\\r\\n]*(?:failed|error|unsuccessful)") &&
           matches(out, "(?im)^[ \\t]*Mass erase successfully achieved[ \\t.!]*\\r?$");
}
}
