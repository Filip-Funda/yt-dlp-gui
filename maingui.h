#ifndef MAINGUI_H
#define MAINGUI_H

#include "template_highlighter.h"
#include <QMainWindow>
#include <QProcess>
#include <QtWidgets/qlabel.h>
#include <QTranslator>
#include <QEvent>
#include <QTimer>


QT_BEGIN_NAMESPACE
namespace Ui {
class MainGUI;
}
QT_END_NAMESPACE

class AppTests;

class MainGUI : public QMainWindow {
    Q_OBJECT

    friend class AppTests;

public:
    MainGUI(QWidget *parent = nullptr);
    ~MainGUI();

protected:
    void changeEvent(QEvent * event) override;

    bool eventFilter(QObject *obj, QEvent *event) override;

private slots:
    void on_directoryButton_clicked();

    void on_downloadButton_clicked();

    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);

    void onProcessNewOutput();

    void enableMediaSettings(const QString & url);

    void on_enButton_clicked();

    void on_czButton_clicked();

    void on_detectButton_clicked();

    void on_addTitleButton_clicked();

    void on_addUploaderButton_clicked();

    void on_addUploadDateButton_clicked();

    void on_addResolutionButton_clicked();

    void on_addExtensionButton_clicked();

    void on_addPlaylistOrderButton_clicked();

    void on_addPlaylistVideoTitleButton_clicked();

    void on_addPlaylistPlaylistTitleButton_clicked();

    void on_addPlaylistUploaderButton_clicked();

    void on_addPlaylistExtensionButton_clicked();

private:
    Ui::MainGUI *ui;
    QProcess * process = nullptr;
    QProcess * m_probeProcess = nullptr;
    QTranslator appTranslator;

    QString ytdlpPath;
    QString ffmpegPath;
    QString jsRuntimePath;
    QStringList args;

    QColor errorColor;
    QColor downloadColor;
    QColor finishedColor;

    static const QRegularExpression progressRegex;

    QTimer * debounceTimer;

    enum class StatusState {
        Waiting,
        BinariesNotFound,
        Starting,
        Downloading,
        FailedToStart,
        Finished,
        DownloadError
    };

    StatusState currentStatusState = StatusState::Waiting;

    enum class StatusColor {
        Red,
        Yellow,
        Green,
        White
    };

    StatusColor currentStatusColor = StatusColor::White;

    QStringList addHomebrewPaths() const;

    void detectBinaries(bool silent = true);

    void processFoundBinaries(bool ytdlpFound, bool ffmpegFound, bool jsRuntimeFound, bool silent);

    QString getSelectedFormat() const;

    QStringList getAdvancedMediaInfo() const;

    void addArguments(const QString & url, const QString & directoryPath);

    void simpleTabArguments();

    void advancedTabArguments();

    void setLabelColor(QLabel * label, const QColor & color);

    void updateUIColors(bool isDark);

    void setButtonsEnabled(bool enabled);

    struct MediaCodecs {
        QStringList videoCodecs;
        QStringList audioCodecs;
    };

    MediaCodecs m_currentCodecs;

    QString normalizeCodec(const QString & raw) const;

    void fetchCodecs(const QString & url);

    QStringList getSupportedContainers(
        const MediaCodecs & codecs,
        bool audioOnly,
        bool allowAudioTranscode = true,
        const QString & selectedACodec = QString(),
        const QString & selectedVCodec = QString()
    ) const;

    void populateContainerComboBoxes(bool audioOnly);

    void onCodecsFetched(bool success, const MediaCodecs & codecs);

    void showAvailableCodecs();

    static QString sanitizeFilename(const QString & filename);

    static bool isValidUrl(const QString & url);

    static bool isValidDirectory(const QString & path);

    FilenameHighlighter * highlighterSingle = nullptr;

    FilenameHighlighter * highlighterPlaylist = nullptr;
};
#endif // MAINGUI_H
