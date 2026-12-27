#include "Package.hpp"
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QTextCursor>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <memory>
#include <string>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shellapi.h>
#endif

namespace {
const QString cliName = "STM32_Programmer_CLI.exe";
const QUrl stDownload("https://www.st.com/en/development-tools/stm32cubeprog.html");
const QString flashAddress = QStringLiteral("0x%1").arg(updater::flashBaseAddress, 8, 16, QLatin1Char('0'));
bool validCli(const QString &path) {
    const QFileInfo f(path);
    return f.isAbsolute() && f.isFile() && f.fileName().compare(cliName, Qt::CaseInsensitive) == 0;
}
QStringList installedProgrammerRoots() {
    QStringList roots;
    for (const auto &env : {"ProgramFiles", "ProgramFiles(x86)", "ProgramW6432"}) {
        const auto base = qEnvironmentVariable(env);
        if (!base.isEmpty()) {
            const QDir st(QDir(base).filePath("STMicroelectronics/STM32Cube"));
            const auto paths = st.entryList({"STM32CubeProgrammer*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
            for (const auto &p : paths) {
                const QDir root(st.filePath(p));
                roots << root.absolutePath();
                for (const auto &version : root.entryList({"v*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed))
                    roots << root.filePath(version);
            }
        }
    }
    roots.removeDuplicates();
    return roots;
}

QString findCli() {
    const QDir bundled(QDir(QCoreApplication::applicationDirPath()).filePath("programmer"));
    QStringList roots{bundled.absolutePath()};
    for (const auto &version : bundled.entryList({"v*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed))
        roots << bundled.filePath(version);
    roots << installedProgrammerRoots();
    for (const auto &root : roots) {
        const auto p = QDir(root).filePath("bin/" + cliName);
        if (validCli(p)) return QDir::toNativeSeparators(p);
    }
    return {};
}

QString findDfuDriver() {
    for (const auto &root : installedProgrammerRoots()) {
        const QFileInfo driver(QDir(root).filePath("Drivers/DFU_Driver/Driver/STM32Bootloader.inf"));
        if (driver.isFile()) return QDir::toNativeSeparators(driver.absoluteFilePath());
    }
    return {};
}
QLabel *wrapped(const QString &s) {
    auto *l = new QLabel(s);
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    return l;
}
}

class UpdaterWindow final : public QWidget {
public:
    UpdaterWindow() {
        setWindowTitle("Tunuino Firmware Updater");
        setWindowIcon(QIcon(":/branding/tunuino.ico"));
        resize(820, 750);
        setMinimumSize(720, 660);
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(22,18,22,18);
        root->setSpacing(13);
        auto *header = new QHBoxLayout;
        auto *logo = new QLabel;
        logo->setPixmap(QPixmap(":/branding/tunuino.png").scaled(270,90,Qt::KeepAspectRatio,Qt::SmoothTransformation));
        logo->setAccessibleName("Tunuino");
        logo->setAlignment(Qt::AlignCenter);
        logo->setStyleSheet("background:black;");
        header->addWidget(logo);
        auto *heading = new QVBoxLayout;
        auto *title = new QLabel("Firmware Updater");
        QFont tf = title->font(); tf.setPointSize(21); tf.setBold(true); title->setFont(tf);
        heading->addWidget(title);
        heading->addWidget(new QLabel("STM32  •  USB DFU"));
        header->addLayout(heading,1);
        root->addLayout(header);

        auto *connection = new QGroupBox("ECU connection");
        auto *cv = new QVBoxLayout(connection);
        auto *cr = new QHBoxLayout;
        deviceLabel = wrapped("Waiting for bootloader");
        deviceLabel->setObjectName("deviceStatus");
        cr->addWidget(deviceLabel,1);
        detectButton = new QPushButton("Detect ECU");
        cr->addWidget(detectButton);
        cv->addLayout(cr);
        cv->addWidget(wrapped("Bench only: with ECU power off, hold PROGRAM and connect power or USB to enter DFU. Release PROGRAM after startup. Disconnect other DFU devices."));
        auto *engineRow = new QHBoxLayout;
        engineLabel = wrapped("Programming engine not configured");
        engineRow->addWidget(engineLabel,1);
        driverButton = new QPushButton("Install STM32 drivers");
        engineRow->addWidget(driverButton);
        cv->addLayout(engineRow);
        root->addWidget(connection);

        auto *packageGroup = new QGroupBox("Firmware file");
        auto *pv = new QVBoxLayout(packageGroup);
        auto *pr = new QHBoxLayout;
        packageLabel = wrapped("Select a local firmware .bin file.");
        pr->addWidget(packageLabel,1);
        browseButton = new QPushButton("Select .bin…");
        pr->addWidget(browseButton);
        pv->addLayout(pr);
        signatureLabel = wrapped("No firmware file selected");
        signatureLabel->setStyleSheet("color:#64748b;");
        pv->addWidget(signatureLabel);
        root->addWidget(packageGroup);

        safety = new QCheckBox("I confirmed the ECU hardware, backed up the settings, and disconnected the actuators.");
        safety->setToolTip("Writing at the internal flash base replaces the boot area and may overwrite settings. MCU identification alone does not identify a board.");
        root->addWidget(safety);

        stateLabel = wrapped("Select a firmware file and connect the ECU in USB DFU mode before programming.");
        stateLabel->setObjectName("state");
        root->addWidget(stateLabel);
        progress = new QProgressBar;
        progress->setRange(0,100);
        progress->setValue(0);
        root->addWidget(progress);
        auto *actions = new QHBoxLayout;
        flashButton = new QPushButton("Flash Firmware");
        flashButton->setObjectName("primary");
        flashButton->setMinimumHeight(40);
        actions->addWidget(flashButton,1);
        eraseButton = new QPushButton("Full Erase…");
        eraseButton->setMinimumHeight(40);
        eraseButton->setToolTip("Erase all internal flash, including the firmware, settings stored in flash and any installed bootloader.");
        actions->addWidget(eraseButton);
        saveButton = new QPushButton("Save log…");
        saveButton->setMinimumHeight(40);
        actions->addWidget(saveButton);
        root->addLayout(actions);
        auto *logTitle = new QLabel("Programming log");
        root->addWidget(logTitle);
        log = new QPlainTextEdit;
        log->setReadOnly(true);
        log->setMaximumBlockCount(4000);
        log->setMinimumHeight(100);
        log->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        root->addWidget(log,1);

        setStyleSheet(R"(
            QWidget { background:#f3f5f8; color:#162338; font-family:"Segoe UI"; font-size:13px; }
            QGroupBox { background:white; border:1px solid #cbd5e1; border-radius:7px; margin-top:12px; padding:13px 10px 8px; font-weight:600; }
            QGroupBox::title { subcontrol-origin:margin; left:10px; padding:0 5px; background:#f3f5f8; }
            QLabel, QCheckBox { background:transparent; }
            QPushButton { background:white; border:1px solid #aebaca; border-radius:5px; padding:7px 12px; }
            QPushButton:hover { background:#e6edf6; }
            QPushButton:disabled { background:#e5e9ef; color:#8894a3; border-color:#d5dbe3; }
            QPushButton#primary { color:white; background:#205a91; border:1px solid #205a91; font-weight:600; }
            QPushButton#primary:hover { background:#184a7b; }
            QPushButton#primary:disabled { background:#9aabba; border-color:#9aabba; }
            QLabel#deviceStatus { font-weight:600; }
            QLabel#state { font-weight:600; }
            QProgressBar { border:1px solid #cbd5e1; border-radius:4px; background:white; text-align:center; min-height:20px; }
            QProgressBar::chunk { background:#2878b6; border-radius:3px; }
            QPlainTextEdit { background:#14202d; color:#e4e9ef; border-radius:5px; padding:5px; }
        )");

        connect(browseButton,&QPushButton::clicked,this,[this]{ chooseFirmware(); });
        connect(detectButton,&QPushButton::clicked,this,[this]{ detect(); });
        connect(driverButton,&QPushButton::clicked,this,[this]{ installDfuDriver(); });
        connect(safety,&QCheckBox::toggled,this,[this]{ refresh(); });
        connect(flashButton,&QPushButton::clicked,this,[this]{ beginFlash(); });
        connect(eraseButton,&QPushButton::clicked,this,[this]{ beginErase(); });
        connect(saveButton,&QPushButton::clicked,this,[this]{
            const auto path = QFileDialog::getSaveFileName(this,"Save programming log","Tunuino-Updater.log","Log (*.log);;Text (*.txt)");
            if (!path.isEmpty()) {
                QFile f(path);
                const auto data=log->toPlainText().toUtf8();
                if (!f.open(QIODevice::WriteOnly) || f.write(data)!=data.size() || !f.flush())
                    QMessageBox::warning(this,"Save log","Could not save the log.");
            }
        });
        connect(&process,&QProcess::readyReadStandardOutput,this,[this]{ receive(); });
        connect(&process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),
                this,[this](int code,QProcess::ExitStatus status){ finished(code,status); });
        connect(&process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError e){
            if (e == QProcess::FailedToStart) fail("Unable to start the ST programming engine.");
        });
        process.setProcessChannelMode(QProcess::MergedChannels);
        timer.setSingleShot(true);
        connect(&timer,&QTimer::timeout,this,[this]{
            if (phase == Phase::Detect || phase == Phase::Recheck || phase == Phase::Probe) {
                timedOut=true;
                process.kill(); // read-only discovery/probe only
            }
        });
#ifdef Q_OS_WIN
        connect(&driverTimer,&QTimer::timeout,this,[this]{ checkDriverInstallation(); });
#endif
        QSettings settings;
        cli = settings.value("programmer").toString();
        if (!validCli(cli)) cli=findCli();
        refresh();
        if (validCli(cli)) QTimer::singleShot(0,this,[this]{ detect(); });
    }

    ~UpdaterWindow() override {
#ifdef Q_OS_WIN
        if (driverProcess) CloseHandle(driverProcess);
#endif
    }

protected:
    void closeEvent(QCloseEvent *e) override {
        if (phase != Phase::Idle || process.state()!=QProcess::NotRunning) {
            QMessageBox::information(this,"Operation in progress","Wait for the current ECU operation to finish. Do not disconnect power or USB.");
            e->ignore();
        } else e->accept();
    }

private:
    enum class Phase {Idle, Detect, Recheck, Probe, Flash, Erase};
    enum class Operation {None, Program, Erase};
    Phase phase=Phase::Idle;
    Operation operation=Operation::None;
    QProcess process;
    QTimer timer;
#ifdef Q_OS_WIN
    QTimer driverTimer;
    HANDLE driverProcess=nullptr;
#endif
    bool timedOut=false;
    QString cli, outputText;
    updater::Package pkg;
    updater::Device device, selected;
    std::unique_ptr<QTemporaryDir> stage;
    QString stagedFile;
    QLabel *deviceLabel=nullptr,*engineLabel=nullptr,*packageLabel=nullptr,*signatureLabel=nullptr,*stateLabel=nullptr;
    QPushButton *detectButton=nullptr,*driverButton=nullptr,*browseButton=nullptr,*flashButton=nullptr,*eraseButton=nullptr,*saveButton=nullptr;
    QCheckBox *safety=nullptr;
    QProgressBar *progress=nullptr;
    QPlainTextEdit *log=nullptr;

    bool isIdle() const {
#ifdef Q_OS_WIN
        if (driverProcess) return false;
#endif
        return phase==Phase::Idle && process.state()==QProcess::NotRunning;
    }

    bool canModifyFlash() const {
        return isIdle() && device.valid() && safety->isChecked() && validCli(cli);
    }

    void refresh() {
        const bool idle=isIdle();
        engineLabel->setText(validCli(cli) ? "ST programming engine: ready" : "Install STM32CubeProgrammer to use USB DFU");
        engineLabel->setToolTip(cli);
        detectButton->setEnabled(idle);
        driverButton->setEnabled(idle);
        browseButton->setEnabled(idle);
        safety->setEnabled(idle);
        flashButton->setEnabled(canModifyFlash() && pkg.valid());
        eraseButton->setEnabled(canModifyFlash());
        if (device.valid()) {
            deviceLabel->setText("DFU detected  •  Serial: " + device.serial);
            deviceLabel->setStyleSheet("color:#17643e;");
        } else {
            deviceLabel->setText(device.error.isEmpty() ? "ECU not detected" : device.error);
            deviceLabel->setStyleSheet("color:#92600f;");
        }
        if (pkg.valid()) {
            const auto description = pkg.version.isEmpty() ? QFileInfo(pkg.sourcePath).fileName()
                                                          : "Firmware package  •  Version " + pkg.version;
            packageLabel->setText(description + "  •  " + QString::number(pkg.image.size()) + " bytes");
            packageLabel->setToolTip(QDir::toNativeSeparators(pkg.sourcePath));
            signatureLabel->setText(pkg.signature.isEmpty()
                ? "Raw BIN  •  Flash base: " + flashAddress + "  •  Confirm compatibility with your ECU."
                : "Package integrity verified  •  " + pkg.signature);
        } else {
            packageLabel->setText(pkg.error.isEmpty() ? "Select a local firmware .bin file." : pkg.error);
            packageLabel->setToolTip({});
            signatureLabel->setText("No valid firmware file selected");
        }
    }

    void installDfuDriver() {
        if (!isIdle()) return;
#ifdef Q_OS_WIN
        const auto inf=findDfuDriver();
        if (!inf.isEmpty()) {
            wchar_t systemDir[MAX_PATH]{};
            const auto length=GetSystemDirectoryW(systemDir,MAX_PATH);
            if (!length || length>=MAX_PATH) {
                stateLabel->setText("Could not locate the Windows driver installer.");
                return;
            }
            const auto program=std::wstring(systemDir)+L"\\pnputil.exe";
            const auto arguments=(QStringLiteral("/add-driver \"%1\" /install").arg(inf)).toStdWString();
            SHELLEXECUTEINFOW request{};
            request.cbSize=sizeof(request);
            request.fMask=SEE_MASK_NOCLOSEPROCESS;
            request.lpVerb=L"runas";
            request.lpFile=program.c_str();
            request.lpParameters=arguments.c_str();
            request.nShow=SW_SHOWNORMAL;
            if (!ShellExecuteExW(&request) || !request.hProcess) {
                stateLabel->setText(GetLastError()==ERROR_CANCELLED ? "Driver installation cancelled."
                                                                   : "Could not start the Windows driver installer.");
                return;
            }
            driverProcess=request.hProcess;
            device={};
            safety->setChecked(false);
            refresh();
            stateLabel->setText("Installing the STM32 USB DFU driver…");
            driverTimer.start(250);
            return;
        }
#endif
        stateLabel->setText("Install STM32CubeProgrammer from ST to obtain the USB DFU driver.");
        if (!QDesktopServices::openUrl(stDownload))
            stateLabel->setText("Could not open the official STM32CubeProgrammer download page.");
    }

#ifdef Q_OS_WIN
    void checkDriverInstallation() {
        if (WaitForSingleObject(driverProcess,0)==WAIT_TIMEOUT) return;
        DWORD result=ERROR_GEN_FAILURE;
        GetExitCodeProcess(driverProcess,&result);
        CloseHandle(driverProcess);
        driverProcess=nullptr;
        driverTimer.stop();
        if (result==ERROR_SUCCESS)
            stateLabel->setText("STM32 USB DFU driver installed. Reconnect the ECU in DFU mode and select Detect ECU.");
        else if (result==ERROR_SUCCESS_REBOOT_REQUIRED)
            stateLabel->setText("STM32 USB DFU driver installed. Restart Windows to finish.");
        else
            stateLabel->setText(QStringLiteral("STM32 driver setup exited with code %1.").arg(result));
        refresh();
    }
#endif
    void chooseFirmware() {
        if (phase!=Phase::Idle) return;
        const auto p=QFileDialog::getOpenFileName(this,"Select firmware file",pkg.sourcePath,
            "Firmware binary (*.bin);;Verified firmware package (BUILD-INFO.json)");
        if (p.isEmpty()) return;
        pkg=updater::loadFirmware(p);
        safety->setChecked(false);
        progress->setValue(0);
        stateLabel->setText(pkg.valid() ? "Firmware loaded. Confirm the ECU and bench setup before flashing."
                                        : "Firmware file rejected. See the details above.");
        refresh();
    }
    void detect() {
        if (!isIdle()) return;
        if (!validCli(cli)) cli=findCli();
        if (!validCli(cli)) {
            stateLabel->setText("Install STM32CubeProgrammer before detecting the ECU.");
            refresh();
            return;
        }
        device={}; safety->setChecked(false);
        progress->setRange(0,100); progress->setValue(0);
        stateLabel->setText("Searching for STM32 bootloader…");
        launch(Phase::Detect,{"-l","usb"});
    }
    void beginFlash() {
        if (!canModifyFlash() || !pkg.valid()) return;
        const auto name = pkg.version.isEmpty() ? QFileInfo(pkg.sourcePath).fileName()
                                                : QStringLiteral("firmware package %1").arg(pkg.version);
        const auto answer=QMessageBox::warning(this,"Confirm firmware installation",
            "Install " + name + " on DFU serial " + device.serial +
            " at " + flashAddress + "?\n\nThis replaces the boot area and may overwrite ECU settings. "
            "Use stable bench power; do not connect actuators, unplug USB or switch off the ECU while programming.\n\n"
            "Use a trusted image built for the exact ECU hardware and flash address.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No);
        if(answer!=QMessageBox::Yes) return;
        const auto fresh=updater::loadFirmware(pkg.sourcePath);
        if (!fresh.valid() || fresh.hash!=pkg.hash || fresh.signature!=pkg.signature || fresh.version!=pkg.version) {
            pkg={}; fail("Firmware file changed or failed validation. Select it again."); return;
        }
        // Flash the exact validated bytes, not a mutable file in Downloads.
        stage=std::make_unique<QTemporaryDir>();
        if(!stage->isValid()) { fail("Unable to create secure temporary image.");return; }
        stagedFile=stage->filePath("firmware.bin");
        QFile f(stagedFile);
        if(!f.open(QIODevice::WriteOnly|QIODevice::NewOnly) || f.write(fresh.image)!=fresh.image.size() || !f.flush()) {
            f.close(); fail("Unable to stage firmware image."); return;
        }
        f.close();
        recheck(Operation::Program);
    }

    void beginErase() {
        if (!canModifyFlash()) return;
        const auto answer=QMessageBox::warning(this,"Confirm full erase",
            "Erase all internal flash on DFU serial " + device.serial +
            "?\n\nThis permanently removes the firmware, settings stored in flash and any installed "
            "bootloader. Keep the ECU in DFU mode until compatible firmware has been programmed.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No);
        if (answer==QMessageBox::Yes) recheck(Operation::Erase);
    }

    void recheck(Operation next) {
        operation=next;
        selected=device;
        progress->setRange(0,100);
        progress->setValue(0);
        stateLabel->setText("Rechecking the connected ECU before modifying internal flash…");
        launch(Phase::Recheck,{"-l","usb"});
    }
    void launch(Phase next,const QStringList &args) {
        phase=next; timedOut=false; outputText.clear();
        // Keep the tool's working directory alongside its required DLLs and databases.
        process.setProgram(cli);
        process.setWorkingDirectory(QFileInfo(cli).absolutePath());
        process.setArguments(args);
        refresh();
        log->appendPlainText("\n> STM32_Programmer_CLI " + args.join(" "));
        if (next==Phase::Flash || next==Phase::Erase) timer.stop();
        else timer.start(20000);
        process.start();
    }
    void receive() {
        const auto part=QString::fromLocal8Bit(process.readAllStandardOutput());
        if(part.isEmpty()) return;
        outputText+=part;
        log->moveCursor(QTextCursor::End);
        log->insertPlainText(part);
        log->moveCursor(QTextCursor::End);
        if (phase==Phase::Flash) {
            auto m=QRegularExpression("(\\d{1,3})%").globalMatch(part);
            int pct=-1;
            while(m.hasNext()) pct=m.next().captured(1).toInt();
            if(pct>=0) progress->setValue(qBound(0,pct,99));
        }
    }
    void fail(const QString &why) {
        timer.stop(); phase=Phase::Idle; operation=Operation::None;
        stage.reset(); stagedFile.clear(); device={}; safety->setChecked(false);
        progress->setRange(0,100); progress->setValue(0);
        stateLabel->setText(why);
        log->appendPlainText("\n" + why);
        refresh();
    }
    void finished(int exitCode,QProcess::ExitStatus status) {
        receive(); timer.stop();
        const auto previous=phase;
        if (previous==Phase::Idle) return;
        if (timedOut || status!=QProcess::NormalExit || exitCode!=0) {
            fail(previous==Phase::Flash ? "Programming did not finish successfully. Do not use the ECU; re-enter DFU and recover on the bench." :
                 previous==Phase::Erase ? "Full erase did not finish successfully. Keep the ECU in DFU and inspect the log." :
                 timedOut ? "DFU detection timed out. Check USB and the ST driver." : "ST tool returned an error. Read the log and retry detection.");
            return;
        }
        if(previous==Phase::Detect) {
            device=updater::parseDfuList(outputText);
            phase=Phase::Idle;
            stateLabel->setText(device.valid() ? "DFU device detected. Verify the physical board and firmware file." : device.error);
            refresh(); return;
        }
        if(previous==Phase::Recheck) {
            const auto current=updater::parseDfuList(outputText);
            if(!current.valid() || current.serial.compare(selected.serial,Qt::CaseInsensitive)!=0 || current.port!=selected.port) {
                fail("Connected DFU device changed or is ambiguous. Flash was not modified.");return;
            }
            launch(Phase::Probe,{"-c","port="+selected.port}); return;
        }
        if(previous==Phase::Probe) {
            if (operation==Operation::None || (operation==Operation::Program && stagedFile.isEmpty())) {
                fail("No valid flash operation is pending."); return;
            }
            const auto erasing=operation==Operation::Erase;
            const auto error=updater::validateProbe(outputText,selected,erasing ? 0 : pkg.image.size());
            if(!error.isEmpty()) { fail(error+" Flash was not modified.");return; }
            if (erasing) {
                progress->setRange(0,0);
                stateLabel->setText("Erasing all internal flash. Keep the ECU powered and connected.");
                launch(Phase::Erase,{"-c","port="+selected.port,"-e","all"});
                return;
            }
            stateLabel->setText("Programming and verifying flash. Keep the ECU powered. Do not disconnect USB.");
            launch(Phase::Flash,{"-c","port="+selected.port,"-d",stagedFile,flashAddress,"-v"});
            return;
        }
        if(previous==Phase::Erase) {
            if(!updater::confirmedErase(outputText)) {
                fail("The programming engine did not confirm full erase. Keep the ECU in DFU and inspect the log.");
                return;
            }
            phase=Phase::Idle; operation=Operation::None; device={};
            safety->setChecked(false);
            progress->setRange(0,100); progress->setValue(100);
            stateLabel->setText("Full erase confirmed. Keep the ECU in DFU to install firmware.");
            log->appendPlainText("\nInternal flash erase confirmed by the programming engine.");
            refresh(); return;
        }
        if(previous==Phase::Flash) {
            if(!updater::verifiedFlash(outputText)) {
                fail("The programming engine did not confirm successful verification. Do not use the ECU; inspect the log and recover in DFU.");return;
            }
            phase=Phase::Idle; operation=Operation::None; stage.reset(); stagedFile.clear(); device={};
            safety->setChecked(false);
            progress->setValue(100);
            stateLabel->setText("Firmware written and verified. Exit DFU and power-cycle the ECU on the bench.");
            log->appendPlainText("\nVerified successfully. Release PROGRAM and restart ECU normally. Confirm ECU signature in Tunuino before connecting any engine outputs.");
            refresh();
        }
    }
};

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    app.setOrganizationName("Tunuino");
    app.setApplicationName("Tunuino Firmware Updater");
    app.setApplicationVersion(TUNUINO_UPDATER_VERSION);
    UpdaterWindow window;
    window.show();
    return app.exec();
}
