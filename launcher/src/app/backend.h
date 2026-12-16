// joyride launcher - what the QML front end drives: the games and their
// state, installing (from the player's own copy), preparing joyride (the
// recompilation, from GTA's executable), the settings, playing.
#pragma once
#include <QObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStringList>
#include <QVariant>

class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList games READ games NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString task READ task NOTIFY busyChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString log READ log NOTIFY logChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY busyChanged)
    Q_PROPERTY(bool joyrideReady READ joyrideReady NOTIFY changed)
    Q_PROPERTY(QStringList steamInstalls READ steamInstalls NOTIFY changed)   // GTA's
    Q_PROPERTY(bool canPrepare READ canPrepare NOTIFY changed)                 // GTA or GTA2 installed
    Q_PROPERTY(QString homeDir READ homeDir CONSTANT)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(bool fullscreen READ fullscreen NOTIFY settingsChanged)   // the launcher too, as the game

public:
    explicit Backend(QObject *parent = nullptr);

    QVariantList games() const;
    bool busy() const { return !task_.isEmpty(); }
    QString task() const { return task_; }
    double progress() const { return progress_; }
    QString log() const { return log_.join('\n'); }
    QString lastError() const { return error_; }
    bool joyrideReady() const;                                      // every installed game's joyride made
    bool canPrepare() const;
    QStringList steamInstalls() const;
    Q_INVOKABLE QStringList steamInstallsFor(const QString &id) const;   // gta1, gta2
    Q_INVOKABLE bool ready(const QString &id) const;                // this game's joyride made (London: GTA's)
    QString homeDir() const;
    bool playing() const { return playing_; }
    QString version() const { return QStringLiteral(JOYRIDE_VERSION); }
    bool fullscreen() const { return readCfg().value("fullscreen") != "0"; }

    Q_INVOKABLE void installFrom(const QString &id, const QString &path);
    Q_INVOKABLE void uninstall(const QString &id);
    Q_INVOKABLE void prepare();                                     // build joyride from each installed game's executable
    Q_INVOKABLE void play(const QString &id);
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void clearError();

    // the settings (joyride.cfg, shared with the in-game F1 menu)
    Q_INVOKABLE QVariantList settingsModel() const;                 // [{key, label, options:[{value,label}], value}]
    Q_INVOKABLE void setSetting(const QString &key, const QString &value);

    // what to look for when choosing a file for `id` (the browser's filter)
    Q_INVOKABLE QStringList sourceFilters(const QString &id) const;
    Q_INVOKABLE QString sourceHint(const QString &id) const;

signals:
    void changed();
    void busyChanged();
    void progressChanged();
    void logChanged();
    void finished(bool ok, const QString &message);
    void playingChanged();
    void settingsChanged();

private:
    void begin(const QString &task);
    void end(bool ok, const QString &message);
    void addLog(const QString &line);
    void setError(const QString &message);
    void setProgress(double p);
    void runInstall(const QString &id, const QString &path);
    void runSteps();                                                // prepare()'s commands, one after another

    QString sourceDir() const;                                      // joyride's source (build/, tools/)
    QString bundledSource() const;                                  // the AppImage's, or empty
    bool syncSource();                                              // copied out of the AppImage
    QString runtimeDir() const;                                     // a release's prebuilt runtime, or empty
    QString compiler() const;                                       // its C compiler
    QProcessEnvironment toolEnv() const;                            // its libraries, Python and compiler
    QString python() const;                                         // the tools' Python
    QString joyrideBinary(const QString &base) const;               // gta1's or gta2's program
    QString stampPath(const QString &base) const;                   // the version it was made at
    QString sourceStamp() const;                                    // the source's version, "" outside a release
    QString cfgPath() const;
    QMap<QString, QString> readCfg() const;

    QProcess *proc_ = nullptr;
    QList<QPair<QString, QStringList>> steps_;
    QStringList made_;                                              // the games prepare() makes
    QString task_, error_;
    QStringList log_;
    double progress_ = 0;
    bool playing_ = false;
};
