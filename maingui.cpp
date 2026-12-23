#include "maingui.h"
#include "./ui_maingui.h"
#include "constants.h"
#include <QFileDialog>
#include <QDir>
#include <QProcess>
#include <QProgressBar>
#include <QRegularExpression>
#include <QStyleFactory>
#include <QColor>
#include <QPalette>
#include <QGuiApplication>
#include <QStyleHints>
#include <QMessageBox>
#include <QUrl>
#include <QFile>
#include <QKeyEvent>
#include <QFontMetrics>
#include <QTimer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonValue>
#include <QSet>


MainGUI::MainGUI(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainGUI)
    , process(nullptr) {

    ui->setupUi(this);

    // set error label invisible by default and remain size
    auto sp = ui->errorLabel->sizePolicy();
    sp.setRetainSizeWhenHidden(true);
    ui->errorLabel->setSizePolicy(sp);
    ui->errorLabel->hide();

    // set detect binaries button invsible by default
    ui->detectButton->hide();

    // set language automatically from system
    const QStringList uiLanguages = QLocale::system().uiLanguages();
    for (const QString & locale : uiLanguages) {
        const QString baseName = "yt-dlp-gui_" + QLocale(locale).name();

        if (appTranslator.load(":/i18n/" + baseName)) {
            qApp->installTranslator(&appTranslator);
            break;
        }
    }

    // connect color mode change in OS
    auto hints = QGuiApplication::styleHints();
    connect(hints, &QStyleHints::colorSchemeChanged, this, [this](Qt::ColorScheme scheme) {
        updateUIColors(scheme == Qt::ColorScheme::Dark);
    });

    // create timer to wait when user stops typing
    debounceTimer = new QTimer(this);
    debounceTimer->setSingleShot(true);

    connect(ui->urlInput, &QLineEdit::textChanged, this, [this](const QString & url) {
        debounceTimer->stop();

        ui->settingsTab->setEnabled(false);
        setButtonsEnabled(false);

        QString trimmedUrl = url.trimmed();
        if (trimmedUrl.isEmpty()) {
            ui->errorLabel->hide();
            return;
        }

        if (!isValidUrl(trimmedUrl)) {
            ui->errorLabel->setText(tr("Invalid URL!"));
            ui->errorLabel->show();
            return;
        }

        ui->errorLabel->hide();
        debounceTimer->start(700);
    });

    // when user stopped typing, call enable media settings method
    connect(debounceTimer, &QTimer::timeout, this, [this]() {
        enableMediaSettings(ui->urlInput->text().trimmed());
    });

    // initial color update
    updateUIColors(hints->colorScheme() == Qt::ColorScheme::Dark);

    // progress bar not natively rendering in macOS (idk why), using Fusion style
    ui->progressBar->setStyle(QStyleFactory::create("Fusion"));

    // automatically update available codecs
    // connect(ui->audioContainerDropdown, &QComboBox::currentTextChanged, this, [this]() {
    //     showAvailableCodecs();
    // });

    // connect(ui->videoContainerDropdown, &QComboBox::currentTextChanged, this, [this]() {
    //     showAvailableCodecs();
    // });

    // connect(ui->advancedFormatTabs, &QTabWidget::currentChanged, this, [this]() {
    //     showAvailableCodecs();
    // });

    // connect(ui->settingsTab, &QTabWidget::currentChanged, this, [this]() {
    //     showAvailableCodecs();
    // });

    // showAvailableCodecs();

    // disable settings tab by default
    ui->settingsTab->setEnabled(false);

    // install event filter so user cant create a new line
    ui->advancedFileNameInput->installEventFilter(this);
    ui->advancedPlaylistFileNameInput->installEventFilter(this);
    ui->fileNameInput->installEventFilter(this);

    highlighterSingle = new FilenameHighlighter(ui->advancedFileNameInput->document(), true);
    highlighterPlaylist = new FilenameHighlighter(ui->advancedPlaylistFileNameInput->document(), false);

    // automatically detect binaries
    detectBinaries(true);
}

bool MainGUI::eventFilter(QObject * obj, QEvent * event) {
    if (event->type() == QEvent::KeyPress) {
        QKeyEvent * keyEvent = static_cast<QKeyEvent *>(event);
        if (keyEvent->key() == Qt::Key_Return || keyEvent->key() == Qt::Key_Enter) {
            return true;
        }

        if (obj == ui->advancedFileNameInput || obj == ui->fileNameInput) {
            QString text = keyEvent->text();
            if (!text.isEmpty()) {
                static const QString forbiddenChars = "<>:\"/\\|?*";
                for (int i = 0; i < text.length(); ++i) {
                    if (forbiddenChars.contains(text.at(i))) {
                        return true;
                    }
                }
            }

            int maxLen = 256;

            if (ui->advancedFileNameInput->toPlainText().length() >= maxLen) {
                if (keyEvent->key() != Qt::Key_Backspace &&
                    keyEvent->key() != Qt::Key_Delete &&
                    keyEvent->key() != Qt::Key_Left &&
                    keyEvent->key() != Qt::Key_Right &&
                    keyEvent->key() != Qt::Key_Up &&
                    keyEvent->key() != Qt::Key_Down &&
                    !keyEvent->modifiers().testFlag(Qt::ControlModifier))
                {
                    return true;
                }
            }
        }
    }

    return QMainWindow::eventFilter(obj, event);
}

MainGUI::~MainGUI() {
    if (process) {
        process->kill();
        delete process;
    }

    delete highlighterSingle;
    delete highlighterPlaylist;

    delete ui;
}

void MainGUI::on_directoryButton_clicked() {
    QString directoryPath = QFileDialog::getExistingDirectory(this, tr("Select destination directory"), QDir::homePath());
    if (!directoryPath.isEmpty())
    {
        ui->pathPrint->setText(directoryPath);
    }
}

void MainGUI::on_downloadButton_clicked() {
    if (!QFile::exists(ytdlpPath) || !QFile::exists(ffmpegPath)) {
        QMessageBox::warning(this, tr("Warning"), tr("Binaries disappeared! Checking again..."));

        detectBinaries(false);
        return;
    }

    // reset label
    ui->errorLabel->hide();

    // reset progress bar
    ui->progressBar->setValue(0);

    QString url = ui->urlInput->text().trimmed();
    if (url.isEmpty()) {
        ui->errorLabel->setText(tr("URL is missing!"));
        ui->errorLabel->show();
        return;
    }

    if (!isValidUrl(url)) {
        ui->errorLabel->setText(tr("Invalid URL!"));
        ui->errorLabel->show();
        return;
    }

    QString directoryPath = ui->pathPrint->text().trimmed();
    if (directoryPath.isEmpty()) {
        ui->errorLabel->setText(tr("Directory path is missing!"));
        ui->errorLabel->show();
        return;
    }

    if (!isValidDirectory(directoryPath)) {
        ui->errorLabel->setText(tr("Cannot write into selected directory!"));
        ui->errorLabel->show();
        return;
    }

    ui->errorLabel->hide();

    if (process) {
        process->kill();
        delete process;
    }

    process = new QProcess(this);

    // connect to finished and newOutput events
    connect(process, &QProcess::finished, this, &MainGUI::onProcessFinished);
    connect(process, &QProcess::readyReadStandardOutput, this, &MainGUI::onProcessNewOutput);

    process->setWorkingDirectory(directoryPath);

    // arguments for download
    args.clear();
    addArguments(url, directoryPath);

    setLabelColor(ui->status, downloadColor);
    currentStatusColor = StatusColor::Yellow;
    currentStatusState = StatusState::Starting;
    ui->status->setText(tr("Starting download..."));

    process->start(ytdlpPath, args);

    if (!process->waitForStarted(3000)) {
        setLabelColor(ui->status, errorColor);
        currentStatusColor = StatusColor::Red;
        currentStatusState = StatusState::FailedToStart;

        ui->status->setText(tr("Failed to start download!"));
        ui->downloadButton->setEnabled(true);

        ui->downloadButton->setText(tr("Download"));
        ui->directoryButton->setEnabled(true);
        return;
    }

    currentStatusState = StatusState::Downloading;
    ui->status->setText(tr("Downloading..."));
    setButtonsEnabled(false);
    ui->downloadButton->setText(tr("Downloading..."));
}

void MainGUI::on_detectButton_clicked() {
    detectBinaries(false);
}

void MainGUI::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus) {
    setButtonsEnabled(true);
    ui->downloadButton->setText(tr("Download"));

    // set status according to exit code
    if (exitStatus == QProcess::NormalExit && exitCode == 0) {
        setLabelColor(ui->status, finishedColor);
        currentStatusColor = StatusColor::Green;
        currentStatusState = StatusState::Finished;
        ui->status->setText(tr("Download finished!"));
    } else {
        setLabelColor(ui->status, errorColor);
        currentStatusColor = StatusColor::Red;
        currentStatusState = StatusState::DownloadError;
        ui->status->setText(tr("Error, download failed!"));

        QString errorOutput = process->readAllStandardError();
        if (errorOutput.isEmpty()) {
            errorOutput = tr("Unknown error (exit code: %1)").arg(exitCode);
        }

        QMessageBox::critical(this, tr("Download Failed"),
                              tr("The download process failed.\n\nError details:\n%1").arg(errorOutput));
    }
}

const QRegularExpression MainGUI::progressRegex(R"((\d+\.?\d*)%)");

void MainGUI::onProcessNewOutput() {
    while (process->canReadLine()) {
        QString line = process->readLine().trimmed();

        // match download progress with regexp, update progress bar
        if (line.contains("[download]")) {
            QRegularExpressionMatch match = progressRegex.match(line);

            if (match.hasMatch()) {
                double percentage = match.captured(1).toDouble();
                int value = qRound(percentage);
                ui->progressBar->setValue(value);
            }
        }
    }
}

void MainGUI::setLabelColor(QLabel * label, const QColor & color) {
    if (!label) {
        return;
    }

    QPalette palette = label->palette();
    palette.setColor(QPalette::WindowText, color);
    label->setPalette(palette);
}

void MainGUI::updateUIColors(bool isDark) {
    if (isDark) {
        switch (currentStatusColor) {
            case StatusColor::Red:
                setLabelColor(ui->status, Constants::DARK_ERROR_COLOR);
                break;
            case StatusColor::Yellow:
                setLabelColor(ui->status, Constants::DARK_DOWNLOAD_COLOR);
                break;
            case StatusColor::Green:
                setLabelColor(ui->status, Constants::DARK_FINISHED_COLOR);
                break;
            default:
                break;
        }

        setLabelColor(ui->errorLabel, Constants::DARK_ERROR_COLOR);

        errorColor = Constants::DARK_ERROR_COLOR;
        downloadColor = Constants::DARK_DOWNLOAD_COLOR;
        finishedColor = Constants::DARK_FINISHED_COLOR;
    } else {
        switch (currentStatusColor) {
            case StatusColor::Red:
                setLabelColor(ui->status, Constants::LIGHT_ERROR_COLOR);
                break;
            case StatusColor::Yellow:
                setLabelColor(ui->status, Constants::LIGHT_DOWNLOAD_COLOR);
                break;
            case StatusColor::Green:
                setLabelColor(ui->status, Constants::LIGHT_FINISHED_COLOR);
                break;
            default:
                break;
        }

        setLabelColor(ui->errorLabel, Constants::LIGHT_ERROR_COLOR);

        errorColor = Constants::LIGHT_ERROR_COLOR;
        downloadColor = Constants::LIGHT_DOWNLOAD_COLOR;
        finishedColor =  Constants::LIGHT_FINISHED_COLOR;
    }
}

void MainGUI::setButtonsEnabled(bool enabled) {
    ui->downloadButton->setEnabled(enabled);
    ui->directoryButton->setEnabled(enabled);
}

QString MainGUI::normalizeCodec(const QString & raw) const {
    QString base = raw.section('.', 0, 0).toLower();
    // video aliases
    if (base == "vp09") return "vp9";
    if (base == "vp08") return "vp8";
    if (base == "hvc1" || base == "hev1") return "hevc";
    if (base == "avc3") return "avc1";

    // audio aliases
    if (base == "ec-3" || base == "ac-3") return "ac3";

    return base;
}

QStringList MainGUI::getSupportedContainers(
    const MediaCodecs & codecs,
    bool audioOnly,
    bool allowAudioTranscode,
    const QString & selectedVCodec,
    const QString & selectedACodec
    ) const
{
    QStringList containers;

    QSet<QString> v = selectedVCodec.isEmpty()
        ? QSet<QString>(codecs.videoCodecs.begin(), codecs.videoCodecs.end())
        : QSet<QString>{selectedVCodec};

    QSet<QString> a = selectedACodec.isEmpty()
        ? QSet<QString>(codecs.audioCodecs.begin(), codecs.audioCodecs.end())
        : QSet<QString>{selectedACodec};

    bool hasVideo = !v.isEmpty();
    bool hasAudio = !a.isEmpty();

    // AUDIO ONLY
    if (audioOnly) {
        if (!hasAudio) return containers;

        if (a.contains("mp4a")) containers << "m4a";
        if (a.contains("opus")) containers << "opus";
        if (a.contains("vorbis")) containers << "ogg";
        if (a.contains("mp3")) containers << "mp3";
        if (a.contains("flac")) containers << "flac";
        if (a.contains("wav") || a.contains("pcm")) containers << "wav";

        if (allowAudioTranscode) {
            if (!containers.contains("mp3")) containers << "mp3";
            if (!containers.contains("m4a")) containers << "m4a";
            if (!containers.contains("opus")) containers << "opus";
            if (!containers.contains("flac")) containers << "flac";
            if (!containers.contains("wav")) containers << "wav";
        }

        return containers;
    }

    // VIDEO
    if (!hasVideo) return containers;

    containers << "mkv"; // mkv is very universal

    bool mp4VideoOk = v.contains("avc1") || v.contains("av01") || v.contains("hevc");
    bool mp4AudioOk = !hasAudio || a.contains("mp4a") || a.contains("mp3") || a.contains("ac3");

    if (mp4VideoOk && mp4AudioOk) {
        containers << "mp4";
    }

    bool webmVideoOk = v.contains("vp9") || v.contains("vp8") || v.contains("av01");
    bool webmAudioOk = !hasAudio || a.contains("opus") || a.contains("vorbis");

    if (webmVideoOk && webmAudioOk) {
        containers << "webm";
    }

    return containers;
}


void MainGUI::fetchCodecs(const QString & url) {
    // if process already running, cancel it so result dont get mixed
    if (m_probeProcess) {
        m_probeProcess->disconnect();
        m_probeProcess->kill();
        m_probeProcess->deleteLater();
    }

    m_probeProcess = new QProcess(this);

    connect(m_probeProcess, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        QProcess * proc = m_probeProcess;
        m_probeProcess = nullptr;
        proc->deleteLater();

        if (status != QProcess::NormalExit || exitCode != 0) {
            onCodecsFetched(false, {});
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(proc->readAllStandardOutput());
        if (doc.isNull() || !doc.isObject()) {
            onCodecsFetched(false, {});
            return;
        }

        const QJsonObject rootObj = doc.object();
        const QJsonArray formats = rootObj.value("formats").toArray();

        QSet<QString> vCodecs, aCodecs;

        for (const auto & val : formats) {
            QJsonObject fmt = val.toObject();
            QString vc = fmt["vcodec"].toString();
            QString ac = fmt["acodec"].toString();

            if (!vc.isEmpty() && vc != "none") vCodecs.insert(normalizeCodec(vc));
            if (!ac.isEmpty() && ac != "none") aCodecs.insert(normalizeCodec(ac));
        }

        onCodecsFetched(true, {vCodecs.values(), aCodecs.values()});
    });

    connect(m_probeProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (m_probeProcess) {
            m_probeProcess->deleteLater();
            m_probeProcess = nullptr;
        }
        onCodecsFetched(false, {});
    });


    m_probeProcess->start(ytdlpPath, {"-J", "--no-warnings", url});
}

void MainGUI::onCodecsFetched(bool fetchSuccess, const MediaCodecs & codecs) {
    if (fetchSuccess) {
        ui->errorLabel->hide();
        m_currentCodecs = codecs;

        // ----- only for testing ------

        // qDebug() << "Audio:" << codecs.audioCodecs;
        // qDebug() << "Video:" << codecs.videoCodecs;

        // qDebug() << "AUTO Containers VIDEO:" << getSupportedContainers(m_currentCodecs, false);

        // qDebug() << "Containers VIDEO vp9 + opus:" << getSupportedContainers(m_currentCodecs, false, "vp9", "opus");

        // qDebug() << "AUTO Containers AUDIO NATIVE:" << getSupportedContainers(m_currentCodecs, true, false, "", "");

        // qDebug() << "AUTO Containers AUDIO RECODE:" << getSupportedContainers(m_currentCodecs, true, true, "", "");

        // ------

        // simple tab


        // advanced tab

        ui->audioAudioCodecDropdown->clear();
        ui->audioAudioCodecDropdown->addItems(codecs.audioCodecs);

        qDebug() << codecs.audioCodecs;
        qDebug() << ui->audioAudioCodecDropdown->count();
        qDebug() << ui->audioAudioCodecDropdown->isEnabled();

        ui->videoAudioCodecDropdown->clear();
        ui->videoAudioCodecDropdown->addItems(codecs.audioCodecs);

        // qDebug() << codecs.audioCodecs;
        // qDebug() << ui->videoAudioCodecDropdown->count();

        ui->videoVideoCodecDropdown->clear();
        ui->videoVideoCodecDropdown->addItems(codecs.videoCodecs);

        // qDebug() << codecs.videoCodecs;
        // qDebug() << ui->videoVideoCodecDropdown->count();

        ui->settingsTab->setEnabled(true);
        setButtonsEnabled(true);
    } else {
        ui->errorLabel->setText(tr("Failed to load media info!"));
        ui->errorLabel->show();
    }
}

void MainGUI::enableMediaSettings(const QString &url) {
    ui->settingsTab->setEnabled(false);
    setButtonsEnabled(false);
    ui->errorLabel->hide();

    fetchCodecs(url);
}

// // soon to be deprecated
// void MainGUI::showAvailableCodecs() {
//     // ADVANCED tab has to be selected
//     if (ui->settingsTab->currentIndex() == 1) {
//         if (ui->advancedFormatTabs->currentIndex() == 0) {
//             // AUDIO is selected, set audio codecs
//             ui->audioAudioCodecDropdown->clear();
//             ui->audioAudioCodecDropdown->setEnabled(true);

//             QString currentContainer = ui->audioContainerDropdown->currentText();
//             if (currentContainer == "M4A") {
//                 ui->audioAudioCodecDropdown->addItems({"mp4a", "aac", "alac"});
//             } else if (currentContainer == "WAV") {
//                 ui->audioAudioCodecDropdown->addItems({"pcm"});
//             } else if (currentContainer == "OGG") {
//                 ui->audioAudioCodecDropdown->addItems({"opus", "vorbis"});
//             } else {
//                 ui->audioAudioCodecDropdown->addItems({currentContainer.toLower()});
//                 ui->audioAudioCodecDropdown->setEnabled(false);
//             }
//         } else {
//             // VIDEO is selected, set audio and video codecs
//             ui->videoAudioCodecDropdown->clear();
//             ui->videoVideoCodecDropdown->clear();

//             ui->videoAudioCodecDropdown->setEnabled(true);
//             ui->videoVideoCodecDropdown->setEnabled(true);

//             QString currentContainer = ui->videoContainerDropdown->currentText();
//             if (currentContainer == "MP4") {
//                 ui->videoVideoCodecDropdown->addItems({"avc1 (H.264)", "av01 (AV1)", "hev1 (H.265)"});
//                 ui->videoAudioCodecDropdown->addItems({"mp4a (AAC)", "mp3"});
//             } else if (currentContainer == "MKV") {
//                 ui->videoVideoCodecDropdown->addItems({"avc1 (H.264)", "vp9", "av01 (AV1)", "hev1 (H.265)"});
//                 ui->videoAudioCodecDropdown->addItems({"mp4a (AAC)", "opus", "mp3", "flac"});
//             } else if (currentContainer == "WebM") {
//                 ui->videoVideoCodecDropdown->addItems({"vp9", "av01 (AV1)"});
//                 ui->videoAudioCodecDropdown->addItems({"opus", "vorbis"});
//             } else if (currentContainer == "MOV") {
//                 ui->videoVideoCodecDropdown->addItems({"avc1 (H.264)", "hev1 (H.265)", "prores"});
//                 ui->videoAudioCodecDropdown->addItems({"mp4a (AAC)", "pcm"});
//             } else if (currentContainer == "AVI") {
//                 ui->videoVideoCodecDropdown->addItems({"mpeg4 (Xvid)", "avc1 (H.264)"});
//                 ui->videoAudioCodecDropdown->addItems({"mp3", "pcm"});
//             } else if (currentContainer == "FLV") {
//                 ui->videoVideoCodecDropdown->addItems({"avc1 (H.264)", "flv1"});
//                 ui->videoAudioCodecDropdown->addItems({"mp4a (AAC)", "mp3"});
//             }
//         }
//     }
// }

void MainGUI::on_addTitleButton_clicked() {
    if (ui->advancedFileNameInput->toPlainText().length() < 247) {
        ui->advancedFileNameInput->insertPlainText(Constants::TITLE_TEMPLATE);
        ui->advancedFileNameInput->setFocus();
    }
}


void MainGUI::on_addUploaderButton_clicked() {
    if (ui->advancedFileNameInput->toPlainText().length() < 244) {
        ui->advancedFileNameInput->insertPlainText(Constants::UPLOADER_TEMPLATE);
        ui->advancedFileNameInput->setFocus();
    }
}


void MainGUI::on_addUploadDateButton_clicked() {
    if (ui->advancedFileNameInput->toPlainText().length() < 241) {
        ui->advancedFileNameInput->insertPlainText(Constants::UPLOAD_DATE_TEMPLATE);
        ui->advancedFileNameInput->setFocus();
    }
}


void MainGUI::on_addResolutionButton_clicked() {
    if (ui->advancedFileNameInput->toPlainText().length() < 242) {
        ui->advancedFileNameInput->insertPlainText(Constants::RESOLUTION_TEMPLATE);
        ui->advancedFileNameInput->setFocus();
    }
}


void MainGUI::on_addExtensionButton_clicked() {
    if (ui->advancedFileNameInput->toPlainText().length() < 249) {
        ui->advancedFileNameInput->insertPlainText(Constants::EXTENSION_TEMPLATE);
        ui->advancedFileNameInput->setFocus();
    }
}

void MainGUI::on_addPlaylistOrderButton_clicked() {
    if (ui->advancedPlaylistFileNameInput->toPlainText().length() < 238) {
        ui->advancedPlaylistFileNameInput->insertPlainText(Constants::PLAYLIST_ORDER_TEMPLATE);
        ui->advancedPlaylistFileNameInput->setFocus();
    }
}


void MainGUI::on_addPlaylistVideoTitleButton_clicked() {
    if (ui->advancedPlaylistFileNameInput->toPlainText().length() < 247) {
        ui->advancedPlaylistFileNameInput->insertPlainText(Constants::TITLE_TEMPLATE);
        ui->advancedPlaylistFileNameInput->setFocus();
    }
}


void MainGUI::on_addPlaylistPlaylistTitleButton_clicked() {
    if (ui->advancedPlaylistFileNameInput->toPlainText().length() < 238) {
        ui->advancedPlaylistFileNameInput->insertPlainText(Constants::PLAYLIST_TITLE_TEMPLATE);
        ui->advancedPlaylistFileNameInput->setFocus();
    }
}


void MainGUI::on_addPlaylistUploaderButton_clicked() {
    if (ui->advancedPlaylistFileNameInput->toPlainText().length() < 244) {
        ui->advancedPlaylistFileNameInput->insertPlainText(Constants::UPLOADER_TEMPLATE);
        ui->advancedPlaylistFileNameInput->setFocus();
    }
}


void MainGUI::on_addPlaylistExtensionButton_clicked() {
    if (ui->advancedPlaylistFileNameInput->toPlainText().length() < 249) {
        ui->advancedPlaylistFileNameInput->insertPlainText(Constants::EXTENSION_TEMPLATE);
        ui->advancedPlaylistFileNameInput->setFocus();
    }
}

