#pragma once

#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QVariantList>

class Backend : public QObject {
    Q_OBJECT

    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY tasksChanged)
    Q_PROPERTY(QVariantList snapperConfigs READ snapperConfigs NOTIFY snapperChanged)
    Q_PROPERTY(QStringList selectedSnapperConfigs READ selectedSnapperConfigs NOTIFY snapperChanged)
    Q_PROPERTY(bool confirmingSnapshots READ confirmingSnapshots NOTIFY snapshotPlanChanged)
    Q_PROPERTY(bool loadingSnapshotPlan READ loadingSnapshotPlan NOTIFY snapshotPlanChanged)
    Q_PROPERTY(bool snapshotPlanSnapperMissing READ snapshotPlanSnapperMissing NOTIFY snapshotPlanChanged)
    Q_PROPERTY(bool snapshotPlanNeedsPrivilege READ snapshotPlanNeedsPrivilege NOTIFY snapshotPlanChanged)
    Q_PROPERTY(bool snapshotPlanReady READ snapshotPlanReady NOTIFY snapshotPlanChanged)
    Q_PROPERTY(bool snapshotPlanPrivilegedRun READ snapshotPlanPrivilegedRun NOTIFY snapshotPlanChanged)
    Q_PROPERTY(bool snapshotPlanAuthCancelled READ snapshotPlanAuthCancelled NOTIFY snapshotPlanChanged)
    Q_PROPERTY(bool snapshotPlanChangedNotice READ snapshotPlanChangedNotice NOTIFY snapshotPlanChanged)
    Q_PROPERTY(QVariantList snapshotPlanEntries READ snapshotPlanEntries NOTIFY snapshotPlanChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY statsChanged)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusChanged)
    Q_PROPERTY(QString logText READ logText NOTIFY logChanged)
    Q_PROPERTY(bool hasSelectedTasks READ hasSelectedTasks NOTIFY tasksChanged)

    Q_PROPERTY(QString omarchyVersion READ omarchyVersion NOTIFY statsChanged)
    Q_PROPERTY(QString kernelVersion READ kernelVersion NOTIFY statsChanged)
    Q_PROPERTY(QString diskUsed READ diskUsed NOTIFY statsChanged)
    Q_PROPERTY(QString diskTotal READ diskTotal NOTIFY statsChanged)
    Q_PROPERTY(QString diskAvail READ diskAvail NOTIFY statsChanged)
    Q_PROPERTY(int diskPercent READ diskPercent NOTIFY statsChanged)
    Q_PROPERTY(QString bootSummary READ bootSummary NOTIFY statsChanged)
    Q_PROPERTY(int pendingUpdates READ pendingUpdates NOTIFY statsChanged)
    Q_PROPERTY(QString cacheSizeText READ cacheSizeText NOTIFY statsChanged)
    Q_PROPERTY(int failedUnits READ failedUnits NOTIFY statsChanged)
    Q_PROPERTY(int orphanCount READ orphanCount NOTIFY statsChanged)
    Q_PROPERTY(QString freedSpaceText READ freedSpaceText NOTIFY statsChanged)

public:
    explicit Backend(QObject *parent = nullptr);
    ~Backend() override;

    QVariantList tasks() const;
    QVariantList snapperConfigs() const;
    QStringList selectedSnapperConfigs() const { return m_selectedSnapperConfigs; }
    bool confirmingSnapshots() const { return m_confirmingSnapshots; }
    bool loadingSnapshotPlan() const { return m_loadingSnapshotPlan; }
    bool snapshotPlanSnapperMissing() const { return m_snapshotPlanSnapperMissing; }
    bool snapshotPlanNeedsPrivilege() const;
    bool snapshotPlanReady() const;
    bool snapshotPlanPrivilegedRun() const { return m_snapshotPlanPrivilegedRun; }
    bool snapshotPlanAuthCancelled() const { return m_snapshotPlanAuthCancelled; }
    bool snapshotPlanChangedNotice() const { return m_snapshotPlanChangedNotice; }
    QVariantList snapshotPlanEntries() const { return m_snapshotPlanEntries; }
    bool scanning() const { return m_scanning; }
    bool running() const { return m_running; }
    double progress() const { return m_progress; }
    QString statusMessage() const { return m_statusMessage; }
    QString logText() const { return m_logText; }
    bool hasSelectedTasks() const;

    QString omarchyVersion() const { return m_omarchyVersion; }
    QString kernelVersion() const { return m_kernelVersion; }
    QString diskUsed() const { return m_diskUsed; }
    QString diskTotal() const { return m_diskTotal; }
    QString diskAvail() const { return m_diskAvail; }
    int diskPercent() const { return m_diskPercent; }
    QString bootSummary() const { return m_bootSummary; }
    int pendingUpdates() const { return m_pendingUpdates; }
    QString cacheSizeText() const { return m_cacheSizeText; }
    int failedUnits() const { return m_failedUnits; }
    int orphanCount() const { return m_orphanCount; }
    QString freedSpaceText() const { return m_freedSpaceText; }

    Q_INVOKABLE void refreshStats();
    Q_INVOKABLE void toggleTask(int index);
    Q_INVOKABLE void toggleAllTasks();
    Q_INVOKABLE void toggleSnapperConfig(const QString &name);
    Q_INVOKABLE void requestPrivilegedSnapshotPlan();
    Q_INVOKABLE void confirmSnapshotPlan();
    Q_INVOKABLE void cancelSnapshotPlan();
    Q_INVOKABLE void startMaintenance();
    Q_INVOKABLE void cancelMaintenance();
    Q_INVOKABLE void clearLog();
    Q_INVOKABLE void retranslate();

    static QString formatBytes(qint64 bytes);
    static QStringList sanitizeSnapperConfigs(const QStringList &configs);
    static QVariantList sanitizeApprovedSnapshotPlan(const QVariantList &entries);
    static bool isTrustedHelper(const QString &path);
    static bool isCompatibleHelper(const QString &path, const QString &expectedApi = QStringLiteral("2"));
    static QStringList buildRootMaintenanceArgs(const QStringList &taskIds, const QVariantList &approvedSnapshotPlan = {});
    static QString buildSnapshotPlanScript(const QStringList &selectedConfigs);
    static QString buildUserScript(const QStringList &taskIds);
    static QString buildPostUpdateScript();

signals:
    void tasksChanged();
    void snapperChanged();
    void snapshotPlanChanged();
    void statsChanged();
    void runningChanged();
    void progressChanged();
    void statusChanged();
    void logChanged();

private:
    struct TaskItem {
        QString id;
        bool requiresRoot = false;
        bool enabled = true;
        QString status = "idle"; // idle, running, done, warning, error, skipped
        QString detail;
    };

    struct SnapperConfigItem {
        QString name;
        QString subvolume;
    };

    void initTasks();
    bool isSnapshotTaskEnabled() const;
    void requestSnapshotPlan(bool keepChangedNotice = false);
    void executeMaintenance();
    QString taskTitle(const QString &id) const;
    QString taskDescription(const QString &id) const;
    int findTaskIndex(const QString &id) const;
    void setTaskState(const QString &id, const QString &status, const QString &detail = {});
    void appendLog(const QString &line);
    void processOutputLine(const QString &line);
    void updateProgress();
    void runNextPhase();
    void runPostUpdatePhase();
    void finishMaintenance(bool cancelled, const QString &errorMsg = {});

    QList<TaskItem> m_tasks;
    QList<SnapperConfigItem> m_snapperConfigs;
    QStringList m_selectedSnapperConfigs;
    bool m_confirmingSnapshots = false;
    bool m_loadingSnapshotPlan = false;
    bool m_snapshotPlanSnapperMissing = false;
    bool m_snapshotPlanPrivilegedRun = false;
    bool m_snapshotPlanAuthCancelled = false;
    bool m_snapshotPlanChangedNotice = false;
    QVariantList m_snapshotPlanEntries;
    QVariantList m_approvedSnapshotPlan;
    QProcess m_statsProcess;
    QProcess m_planProcess;
    QProcess m_workerProcess;
    QString m_outputBuffer;

    bool m_scanning = false;
    bool m_running = false;
    bool m_cancelled = false;
    bool m_rebootRecommended = false;
    bool m_runPostUpdate = false;
    bool m_sysUpdateSucceeded = false;
    int m_phase = 0; // 0 = none, 1 = user tasks, 2 = root tasks, 3 = post-update user tasks
    QStringList m_pendingRootIds;
    double m_progress = 0.0;
    QString m_statusMessage;
    QString m_logText;

    QString m_omarchyVersion = "—";
    QString m_kernelVersion = "—";
    QString m_diskUsed = "—";
    QString m_diskTotal = "—";
    QString m_diskAvail = "—";
    int m_diskPercent = 0;
    qint64 m_diskAvailBytes = -1;
    qint64 m_beforeAvailBytes = -1;
    QString m_bootSummary = "—";
    int m_pendingUpdates = 0;
    QString m_cacheSizeText = "—";
    int m_failedUnits = 0;
    int m_orphanCount = 0;
    QString m_freedSpaceText;
};
