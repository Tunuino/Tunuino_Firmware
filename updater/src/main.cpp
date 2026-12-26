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

namespace {
const QString cliName = "STM32_Programmer_CLI.exe";
const QUrl stDownload("https://www.st.com/en/development-tools/stm32cubeprog.html");
const QUrl firmwareBuilds("https://github.com/Tunuino/Tunuino_Firmware/actions/workflows/proteus-f4.yml");
bool validCli(const QString &path) {
    const QFileInfo f(path);
    return f.isAbsolute() && f.isFile() && f.fileName().compare(cliName, Qt::CaseInsensitive) == 0;
}
QString findCli() {
    QStringList roots;
    roots << QDir(QCoreApplication::applicationDirPath()).filePath("programmer");
    for (const auto &env : {"ProgramFiles", "ProgramFiles(x86)", "ProgramW6432"}) {
        const auto base = qEnvironmentVariable(env);
        if (!base.isEmpty()) {
            const QDir st(QDir(base).filePath("STMicroelectronics/STM32Cube"));
            const auto paths = st.entryList({"STM32CubeProgrammer*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed);
            for (const auto &p : paths) roots << st.filePath(p);
        }
    }
    for (const auto &root : roots) {
        const auto p = QDir(root).filePath("bin/" + cliName);
        if (validCli(p)) return QDir::toNativeSeparators(p);
        // Some ST releases use a version subdirectory.
        const QDir dir(root);
        for (const auto &name : dir.entryList({"v*"}, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed)) {
            const auto versioned = dir.filePath(name + "/bin/" + cliName);
            if (validCli(versioned)) return QDir::toNativeSeparators(versioned);
        }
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
        heading->addWidget(new QLabel("Proteus  •  USB DFU"));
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
        engineButton = new QPushButton("Locate programmer…");
        auto *driver = new QPushButton("ST tools / driver");
        engineRow->addWidget(engineButton);
        engineRow->addWidget(driver);
        cv->addLayout(engineRow);
        root->addWidget(connection);

        auto *packageGroup = new QGroupBox("Firmware package");
        auto *pv = new QVBoxLayout(packageGroup);
        auto *pr = new QHBoxLayout;
        packageLabel = wrapped("Select BUILD-INFO.json from an extracted Tunuino firmware package.");
        pr->addWidget(packageLabel,1);
        browseButton = new QPushButton("Browse…");
        pr->addWidget(browseButton);
        auto *download = new QPushButton("Firmware builds");
        pr->addWidget(download);
        pv->addLayout(pr);
        signatureLabel = wrapped("No package selected");
        signatureLabel->setStyleSheet("color:#64748b;");
        pv->addWidget(signatureLabel);
        root->addWidget(packageGroup);

        safety = new QCheckBox("I confirmed the correct Proteus revision, saved my project, and disconnected engine actuators.");
        safety->setToolTip("A full firmware image can overwrite settings and includes the bootloader. MCU identification alone does not identify a board.");
        root->addWidget(safety);

        stateLabel = wrapped("Connect the ECU in bootloader mode, then select the firmware package.");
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

        connect(browseButton,&QPushButton::clicked,this,[this]{ choosePackage(); });
        connect(detectButton,&QPushButton::clicked,this,[this]{ detect(); });
        connect(engineButton,&QPushButton::clicked,this,[this]{ chooseCli(); });
        connect(driver,&QPushButton::clicked,this,[]{ QDesktopServices::openUrl(stDownload); });
        connect(download,&QPushButton::clicked,this,[]{ QDesktopServices::openUrl(firmwareBuilds); });
        connect(safety,&QCheckBox::toggled,this,[this]{ refresh(); });
        connect(flashButton,&QPushButton::clicked,this,[this]{ beginFlash(); });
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
            if (phase != Phase::Flash && phase != Phase::Idle) {
                timedOut=true;
                process.kill(); // read-only discovery/probe only
            }
        });
        QSettings settings;
        cli = settings.value("programmer").toString();
        if (!validCli(cli)) cli=findCli();
        refresh();
        if (validCli(cli)) QTimer::singleShot(0,this,[this]{ detect(); });
    }

protected:
    void closeEvent(QCloseEvent *e) override {
        if (phase != Phase::Idle || process.state()!=QProcess::NotRunning) {
            QMessageBox::information(this,"Operation in progress","Wait for the current ECU operation to finish. Do not disconnect power or USB.");
            e->ignore();
        } else e->accept();
    }

private:
    enum class Phase {Idle, Detect, Recheck, Probe, Flash};
    Phase phase=Phase::Idle;
    QProcess process;
    QTimer timer;
    bool timedOut=false;
    QString cli, outputText;
    updater::Package pkg;
    updater::Device device, selected;
    std::unique_ptr<QTemporaryDir> stage;
    QString stagedFile;
    QLabel *deviceLabel=nullptr,*engineLabel=nullptr,*packageLabel=nullptr,*signatureLabel=nullptr,*stateLabel=nullptr;
    QPushButton *detectButton=nullptr,*engineButton=nullptr,*browseButton=nullptr,*flashButton=nullptr,*saveButton=nullptr;
    QCheckBox *safety=nullptr;
    QProgressBar *progress=nullptr;
    QPlainTextEdit *log=nullptr;

    void refresh() {
        const bool idle=phase==Phase::Idle && process.state()==QProcess::NotRunning;
        engineLabel->setText(validCli(cli) ? "ST programming engine: ready" : "ST programming engine: install or locate");
        engineLabel->setToolTip(cli);
        detectButton->setEnabled(idle && validCli(cli));
        engineButton->setEnabled(idle);
        browseButton->setEnabled(idle);
        safety->setEnabled(idle);
        flashButton->setEnabled(idle && device.valid() && pkg.valid() && safety->isChecked() && validCli(cli));
        if (device.valid()) {
            deviceLabel->setText("DFU detected  •  Serial: " + device.serial);
            deviceLabel->setStyleSheet("color:#17643e;");
        } else {
            deviceLabel->setText(device.error.isEmpty() ? "ECU not detected" : device.error);
            deviceLabel->setStyleSheet("color:#92600f;");
        }
        if (pkg.valid()) {
            packageLabel->setText("Proteus firmware  •  Version " + pkg.version + "  •  " +
                                  QString::number(pkg.image.size()/1024) + " KiB");
            packageLabel->setToolTip(pkg.manifestPath);
            signatureLabel->setText("SHA-256 verified  •  " + pkg.signature);
        } else {
            packageLabel->setText(pkg.error.isEmpty() ? "Select BUILD-INFO.json from an extracted firmware package." : pkg.error);
            signatureLabel->setText("No valid package selected");
        }
    }
    void chooseCli() {
        if (phase!=Phase::Idle) return;
        const auto p=QFileDialog::getOpenFileName(this,"Locate the installed ST programming engine",cli,"STM32 programmer (STM32_Programmer_CLI.exe)");
        if (p.isEmpty()) return;
        if (!validCli(p)) { QMessageBox::warning(this,"Invalid engine","Select STM32_Programmer_CLI.exe from your trusted ST installation.");return; }
        cli=p;
        QSettings().setValue("programmer",cli);
        device={}; safety->setChecked(false); refresh(); detect();
    }
    void choosePackage() {
        if (phase!=Phase::Idle) return;
        const auto p=QFileDialog::getOpenFileName(this,"Select extracted Tunuino firmware package",pkg.manifestPath,"Firmware package (BUILD-INFO.json)");
        if (p.isEmpty()) return;
        pkg=updater::loadPackage(p);
        safety->setChecked(false);
        progress->setValue(0);
        stateLabel->setText(pkg.valid() ? "Package validated. Confirm the bench and board before flashing." : "Package rejected. Select a complete, matching package.");
        refresh();
    }
    void detect() {
        if (phase!=Phase::Idle || !validCli(cli)) return;
        device={}; safety->setChecked(false);
        progress->setRange(0,100); progress->setValue(0);
        stateLabel->setText("Searching for STM32 bootloader…");
        launch(Phase::Detect,{"-l","usb"});
    }
    void beginFlash() {
        if (phase!=Phase::Idle || !device.valid() || !pkg.valid() || !safety->isChecked() || !validCli(cli)) return;
        const auto answer=QMessageBox::warning(this,"Confirm firmware installation",
            "Install Proteus firmware " + pkg.version + " on DFU serial " + device.serial +
            "?\n\nThis writes the full image including its bootloader. ECU settings may be overwritten. Use stable bench power; do not connect actuators, unplug USB or switch off the ECU while programming.\n\nOnly use a package from your trusted Tunuino build.",
            QMessageBox::Yes|QMessageBox::No,QMessageBox::No);
        if(answer!=QMessageBox::Yes) return;
        const auto fresh=updater::loadPackage(pkg.manifestPath);
        if (!fresh.valid() || fresh.hash!=pkg.hash || fresh.signature!=pkg.signature || fresh.version!=pkg.version) {
            pkg={}; fail("Firmware package changed or failed validation. Select it again."); return;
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
        selected=device;
        progress->setValue(0);
        stateLabel->setText("Rechecking connected ECU before any flash write…");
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
        if(next!=Phase::Flash) timer.start(20000);
        else timer.stop(); // never kill the programmer mid-write on a timer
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
        timer.stop(); phase=Phase::Idle;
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
                 timedOut ? "DFU detection timed out. Check USB and the ST driver." : "ST tool returned an error. Read the log and retry detection.");
            return;
        }
        if(previous==Phase::Detect) {
            device=updater::parseDfuList(outputText);
            phase=Phase::Idle;
            stateLabel->setText(device.valid() ? "DFU device detected. Verify the physical board and select the package." : device.error);
            refresh(); return;
        }
        if(previous==Phase::Recheck) {
            const auto current=updater::parseDfuList(outputText);
            if(!current.valid() || current.serial.compare(selected.serial,Qt::CaseInsensitive)!=0 || current.port!=selected.port) {
                fail("Connected DFU device changed or is ambiguous. No flash write performed.");return;
            }
            launch(Phase::Probe,{"-c","port="+selected.port}); return;
        }
        if(previous==Phase::Probe) {
            const auto error=updater::validateProbe(outputText,selected,pkg.image.size());
            if(!error.isEmpty()) { fail(error+" No flash write performed.");return; }
            stateLabel->setText("Programming and verifying flash. Keep the ECU powered. Do not disconnect USB.");
            launch(Phase::Flash,{"-c","port="+selected.port,"-d",stagedFile,"0x08000000","-v"});
            return;
        }
        if(previous==Phase::Flash) {
            if(!updater::verifiedFlash(outputText)) {
                fail("The programming engine did not confirm successful verification. Do not use the ECU; inspect the log and recover in DFU.");return;
            }
            phase=Phase::Idle; stage.reset(); stagedFile.clear(); device={};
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
    app.setApplicationVersion("0.1.0");
    UpdaterWindow window;
    window.show();
    return app.exec();
}
