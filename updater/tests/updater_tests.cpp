#include "Package.hpp"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtEndian>
#include <iostream>

#define CHECK(x) do { if(!(x)) { std::cerr << "Failed at line " << __LINE__ << ": " << #x << "\n"; return 1; } } while(false)

static bool write(const QString &path,const QByteArray &data) {
    QFile f(path); return f.open(QIODevice::WriteOnly|QIODevice::Truncate) && f.write(data)==data.size();
}
static QJsonObject entry(const QByteArray &data) {
    return {{"bytes",static_cast<double>(data.size())},{"sha256",QString::fromLatin1(QCryptographicHash::hash(data,QCryptographicHash::Sha256).toHex())}};
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    QTemporaryDir tmp;
    CHECK(tmp.isValid());
    const QString manifest=tmp.filePath("BUILD-INFO.json");
    const QString bin=tmp.filePath("Tunuino_Proteus_F4.bin");
    const QString iniPath=tmp.filePath("Tunuino_Proteus_F4.ini");
    const QString sig="Tunuino 2026.12.26.proteus_f4.1234";
    QByteArray image(32768,'\xff');
    qToLittleEndian<quint32>(0x20020000,reinterpret_cast<uchar*>(image.data()));
    qToLittleEndian<quint32>(0x08000101,reinterpret_cast<uchar*>(image.data()+4));
    const auto rawPath=tmp.filePath("custom.BIN");
    const auto standalone=image.left(8192);
    CHECK(write(rawPath,standalone));
    const auto raw=updater::loadFirmware(rawPath);
    CHECK(raw.valid());
    CHECK(raw.image==standalone && raw.version.isEmpty() && raw.signature.isEmpty());
    CHECK(raw.hash==QCryptographicHash::hash(standalone,QCryptographicHash::Sha256).toHex());
    CHECK(!updater::loadFirmware(tmp.filePath("missing.bin")).valid());
    CHECK(write(rawPath,{})); CHECK(!updater::loadFirmware(rawPath).valid());
    CHECK(write(rawPath,standalone.left(7))); CHECK(!updater::loadFirmware(rawPath).valid());
    CHECK(write(rawPath,QByteArray(2*1024*1024+1,'\xff'))); CHECK(!updater::loadFirmware(rawPath).valid());
    auto otherAddress=standalone;
    qToLittleEndian<quint32>(0x08020101,reinterpret_cast<uchar*>(otherAddress.data()+4));
    CHECK(write(rawPath,otherAddress)); CHECK(!updater::loadFirmware(rawPath).valid());
    auto changed=standalone;
    changed[512]='x';
    CHECK(write(rawPath,changed)); CHECK(updater::loadFirmware(rawPath).valid());
    CHECK(updater::loadFirmware(rawPath).hash!=raw.hash);
    const auto wrongExtension=tmp.filePath("custom.hex");
    CHECK(write(wrongExtension,standalone)); CHECK(!updater::loadFirmware(wrongExtension).valid());

    image.replace(512,sig.size()+1,sig.toLatin1()+QByteArray(1,'\0'));
    const QByteArray ini="signature = \"" + sig.toLatin1() + "\"\n";
    QJsonObject m{{"product","Tunuino"},{"board","proteus_f4"},{"target","ARCH_STM32F4"},
        {"image","upstream deliver/rusefi.bin (includes OpenBLT for Proteus F4)"},
        {"package_version","0.1.1"},{"signature",sig}};
    auto saveManifest=[&]{
        m["files"]=QJsonObject{{"Tunuino_Proteus_F4.bin",entry(image)},{"Tunuino_Proteus_F4.ini",entry(ini)}};
        return write(manifest,QJsonDocument(m).toJson());
    };
    CHECK(write(bin,image)); CHECK(write(iniPath,ini)); CHECK(saveManifest());
    CHECK(updater::loadPackage(manifest).valid());
    CHECK(updater::loadFirmware(manifest).signature==sig);
    CHECK(write(bin,image+"x")); CHECK(!updater::loadPackage(manifest).valid()); CHECK(write(bin,image));
    m["board"]="proteus_h7"; CHECK(saveManifest()); CHECK(!updater::loadPackage(manifest).valid());
    m["board"]="proteus_f4"; CHECK(saveManifest());
    CHECK(write(iniPath,ini+"; accidental edit")); CHECK(!updater::loadPackage(manifest).valid()); CHECK(write(iniPath,ini));
    auto original=image;
    image[0]='\x01'; CHECK(write(bin,image)); CHECK(saveManifest()); CHECK(!updater::loadPackage(manifest).valid());
    image=original; CHECK(write(bin,image)); CHECK(saveManifest());
    CHECK(updater::loadPackage(manifest).valid());
    const QString listing="Total number of available STM32 device in DFU mode: 1\r\nDevice Index : USB1\r\nSerial number : ABC123\r\nDevice ID : 0x0419\r\n";
    auto d=updater::parseDfuList(listing); CHECK(d.valid()); CHECK(d.port=="usb1"); CHECK(d.serial=="ABC123");
    auto multi=listing; multi.replace("mode: 1","mode: 2"); CHECK(!updater::parseDfuList(multi).valid());
    auto wrong=listing; wrong.replace("0x0419","0x0450"); CHECK(!updater::parseDfuList(wrong).valid());
    CHECK(!updater::parseDfuList("No DFU device").valid());
    const QString probe="Device ID : 0x419\nSN : ABC123\nDevice flash Size : 2048 KBytes\n";
    CHECK(updater::validateProbe(probe,d,image.size()).isEmpty());
    CHECK(updater::validateProbe(probe,d,0).isEmpty());
    auto switched=probe; switched.replace("ABC123","OTHER"); CHECK(!updater::validateProbe(switched,d,image.size()).isEmpty());
    auto small=probe; small.replace("2048","1024"); CHECK(!updater::validateProbe(small,d,image.size()).isEmpty());
    CHECK(!updater::validateProbe(probe,d,3*1024*1024).isEmpty());
    CHECK(updater::verifiedFlash("Download verified successfully\r\n"));
    CHECK(!updater::verifiedFlash("Download completed\n"));
    CHECK(!updater::verifiedFlash("Error: programming failed\nDownload verified successfully\n"));
    CHECK(updater::confirmedErase("\x1b[32mMass erase successfully achieved\x1b[0m\r\n"));
    CHECK(!updater::confirmedErase("Mass erase ...\n"));
    CHECK(!updater::confirmedErase("Mass erase failed\nMass erase successfully achieved\n"));
    CHECK(!updater::confirmedErase("Error: erase not supported\nMass erase successfully achieved\n"));
    std::cout << "Firmware file and DFU tests passed\n";
}
