#include "backend.h"

#include <algorithm>
#include <sys/stat.h>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QVariantMap>

namespace {
constexpr const char *kSnapshotPreviewHelper = "/usr/lib/systemop/systemop-snapshot-preview";
constexpr const char *kMaintenanceHelper = "/usr/lib/systemop/systemop-maintenance";
constexpr const char *kHelperApiVersion = "4";
}

Backend::Backend(QObject *parent) : QObject(parent) {
    initTasks();

    connect(&m_statsProcess, &QProcess::finished, this, [this](int, QProcess::ExitStatus) {
        const QString out = QString::fromUtf8(m_statsProcess.readAllStandardOutput());
        for (const QString &line : out.split('\n', Qt::SkipEmptyParts)) {
            const int sep = line.indexOf('=');
            if (sep <= 0)
                continue;
            const QString key = line.left(sep).trimmed();
            const QString val = line.mid(sep + 1).trimmed();
            if (key == "OMARCHY_VERSION" && !val.isEmpty())
                m_omarchyVersion = val;
            else if (key == "KERNEL" && !val.isEmpty())
                m_kernelVersion = val;
            else if (key == "UPDATES")
                m_pendingUpdates = val.toInt();
            else if (key == "CACHE_BYTES")
                m_cacheSizeText = formatBytes(val.toLongLong());
            else if (key == "FAILED_UNITS")
                m_failedUnits = val.toInt();
            else if (key == "ORPHANS")
                m_orphanCount = val.toInt();
            else if (key == "SNAPPER_CONFIGS") {
                QList<SnapperConfigItem> parsed;
                QSet<QString> availableNames;
                static const QRegularExpression validName(QStringLiteral("^[A-Za-z0-9._-]+$"));
                for (const QString &entry : val.split(';', Qt::SkipEmptyParts)) {
                    const int colon = entry.indexOf(':');
                    const QString name = (colon >= 0 ? entry.left(colon) : entry).trimmed();
                    const QString subvol = (colon >= 0 ? entry.mid(colon + 1) : QString()).trimmed();
                    if (validName.match(name).hasMatch() && !availableNames.contains(name)) {
                        availableNames.insert(name);
                        parsed.append({name, subvol});
                    }
                }
                m_snapperConfigs = parsed;
                QStringList kept;
                for (const QString &sel : m_selectedSnapperConfigs) {
                    if (availableNames.contains(sel))
                        kept.append(sel);
                }
                if (kept.isEmpty() && availableNames.contains(QStringLiteral("root")))
                    kept.append(QStringLiteral("root"));
                m_selectedSnapperConfigs = kept;
                emit snapperChanged();
            }
        }

        // Read disk usage directly via QStorageInfo for fast, accurate numbers.
        const QStorageInfo root("/");
        if (root.isValid() && root.bytesTotal() > 0) {
            const qint64 used = root.bytesTotal() - root.bytesAvailable();
            m_diskUsed = formatBytes(used);
            m_diskTotal = formatBytes(root.bytesTotal());
            m_diskAvail = formatBytes(root.bytesAvailable());
            m_diskPercent = static_cast<int>((used * 100) / root.bytesTotal());
            m_diskAvailBytes = root.bytesAvailable();

            if (m_beforeAvailBytes >= 0) {
                const qint64 delta = m_diskAvailBytes - m_beforeAvailBytes;
                if (delta > 1024 * 1024)
                    m_freedSpaceText = tr("%1 freed").arg(formatBytes(delta));
                else
                    m_freedSpaceText.clear();
                m_beforeAvailBytes = -1;
            }
        }

        const QStorageInfo boot("/boot");
        if (boot.isValid() && boot.bytesTotal() > 0) {
            const qint64 used = boot.bytesTotal() - boot.bytesAvailable();
            const int pct = static_cast<int>((used * 100) / boot.bytesTotal());
            m_bootSummary = QString("%1 / %2 (%3%)")
                                .arg(formatBytes(used), formatBytes(boot.bytesTotal()))
                                .arg(pct);
        }

        m_scanning = false;
        emit statsChanged();
    });

    connect(&m_planProcess, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus) {
        const bool wasPriv = m_snapshotPlanPrivilegedRun;
        m_snapshotPlanPrivilegedRun = false;
        if (wasPriv && (exitCode == 126 || exitCode == 127)) {
            m_snapshotPlanAuthCancelled = true;
            m_loadingSnapshotPlan = false;
            emit snapshotPlanChanged();
            return;
        }
        const QString out = QString::fromUtf8(m_planProcess.readAllStandardOutput());
        QVariantList entries;
        m_snapshotPlanSnapperMissing = false;
        static const QRegularExpression validName(QStringLiteral("^[A-Za-z0-9._-]+$"));
        static const QRegularExpression validId(QStringLiteral("^[0-9]+$"));
        for (const QString &rawLine : out.split('\n', Qt::SkipEmptyParts)) {
            const QString line = rawLine.trimmed();
            if (line == "PLAN_ERROR=snapper_missing") {
                m_snapshotPlanSnapperMissing = true;
                continue;
            }
            if (!line.startsWith("PLAN_CFG="))
                continue;
            const QStringList parts = line.mid(9).split('|');
            if (parts.size() < 2)
                continue;
            const QString cfg = parts[0].trimmed();
            const QString mode = parts[1].trimmed();
            if (!validName.match(cfg).hasMatch())
                continue;
            QVariantMap entry;
            entry.insert("config", cfg);
            entry.insert("mode", mode);
            if (mode == "readable") {
                QStringList delIds;
                if (parts.size() > 2 && !parts[2].trimmed().isEmpty()) {
                    for (const QString &id : parts[2].trimmed().split(',', Qt::SkipEmptyParts)) {
                        if (validId.match(id.trimmed()).hasMatch())
                            delIds.append(id.trimmed());
                    }
                }
                entry.insert("deleteIds", delIds);
                entry.insert("preserveCount", parts.size() > 3 ? parts[3].toInt() : 0);
                entry.insert("manualCount", parts.size() > 4 ? parts[4].toInt() : 0);
                entry.insert("latestAuto", parts.size() > 5 ? parts[5].trimmed() : QString());
                entry.insert("subvolume", parts.size() > 6 ? parts[6].trimmed() : QString());
            } else if (mode == "error") {
                entry.insert("deleteIds", QStringList{});
                entry.insert("preserveCount", 0);
                entry.insert("manualCount", 0);
                entry.insert("latestAuto", QString());
                entry.insert("subvolume", parts.size() > 2 ? parts[2].trimmed() : QString());
                entry.insert("errorReason", parts.size() > 3 ? parts[3].trimmed() : QString());
            } else {
                entry.insert("deleteIds", QStringList{});
                entry.insert("preserveCount", 0);
                entry.insert("manualCount", 0);
                entry.insert("latestAuto", QString());
                entry.insert("subvolume", parts.size() > 2 ? parts[2].trimmed() : QString());
            }
            entries.append(entry);
        }
        m_snapshotPlanEntries = entries;
        m_loadingSnapshotPlan = false;
        emit snapshotPlanChanged();
    });

    m_workerProcess.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_workerProcess, &QProcess::readyReadStandardOutput, this, [this] {
        m_outputBuffer += QString::fromUtf8(m_workerProcess.readAllStandardOutput());
        int nl = -1;
        while ((nl = m_outputBuffer.indexOf('\n')) != -1) {
            const QString line = m_outputBuffer.left(nl).trimmed();
            m_outputBuffer.remove(0, nl + 1);
            if (!line.isEmpty())
                processOutputLine(line);
        }
    });

    connect(&m_workerProcess, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
        if (!m_outputBuffer.trimmed().isEmpty()) {
            processOutputLine(m_outputBuffer.trimmed());
            m_outputBuffer.clear();
        }

        if (m_cancelled) {
            finishMaintenance(true);
            return;
        }

        if (m_phase == 2 && (exitCode == 126 || exitCode == 127)) {
            for (const QString &id : m_pendingRootIds) {
                const int idx = findTaskIndex(id);
                if (idx >= 0 && (m_tasks[idx].status == "idle" || m_tasks[idx].status == "running"))
                    setTaskState(id, "error", tr("Authentication cancelled"));
            }
            finishMaintenance(false, tr("Administrator authentication was cancelled."));
            return;
        }

        if (exitStatus != QProcess::NormalExit) {
            if (m_phase == 2) {
                for (const QString &id : m_pendingRootIds) {
                    const int idx = findTaskIndex(id);
                    if (idx >= 0 && (m_tasks[idx].status == "idle" || m_tasks[idx].status == "running"))
                        setTaskState(id, "error", tr("Failed"));
                }
            }
            finishMaintenance(false, tr("Maintenance process terminated unexpectedly."));
            return;
        }

        if (m_phase == 2 && exitCode != 0) {
            for (const QString &id : m_pendingRootIds) {
                const int idx = findTaskIndex(id);
                if (idx >= 0 && (m_tasks[idx].status == "idle" || m_tasks[idx].status == "running"))
                    setTaskState(id, "error", tr("Failed"));
            }
            finishMaintenance(false);
            return;
        }

        if (m_phase == 3 && exitCode != 0) {
            m_rebootRecommended = false;
            const int idx = findTaskIndex(QStringLiteral("sys_update"));
            if (idx >= 0 && m_tasks[idx].status != "error")
                setTaskState(QStringLiteral("sys_update"), "error", tr("Failed"));
            finishMaintenance(false);
            return;
        }

        if (m_phase == 1 && !m_pendingRootIds.isEmpty()) {
            runNextPhase();
        } else if (m_phase == 2 && m_runPostUpdate) {
            if (m_sysUpdateSucceeded) {
                runPostUpdatePhase();
            } else {
                const int idx = findTaskIndex(QStringLiteral("sys_update"));
                if (idx >= 0 && (m_tasks[idx].status == "idle" || m_tasks[idx].status == "running"))
                    setTaskState(QStringLiteral("sys_update"), "error", tr("Failed"));
                finishMaintenance(false);
            }
        } else {
            finishMaintenance(false);
        }
    });
}

Backend::~Backend() {
    for (QProcess *proc : {&m_statsProcess, &m_planProcess, &m_workerProcess}) {
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(1000);
        }
    }
}

void Backend::initTasks() {
    m_tasks = {
        {"user_cache", false, true, "idle", {}},
        {"mise_update", false, true, "idle", {}},
        {"sys_update", true, true, "idle", {}},
        {"pkg_journal", true, true, "idle", {}},
        {"snapshots", true, false, "idle", {}},
        {"trim_health", true, true, "idle", {}},
    };
}

QString Backend::taskTitle(const QString &id) const {
    if (id == "user_cache") return tr("User & Browser Caches");
    if (id == "mise_update") return tr("Update mise Tools");
    if (id == "sys_update") return tr("System, AUR & Firmware Updates");
    if (id == "pkg_journal") return tr("Pacman Cache & Journal Cleanup");
    if (id == "snapshots") return tr("Prune Snapper Snapshots");
    if (id == "trim_health") return tr("SSD TRIM & System Health");
    return id;
}

QString Backend::taskDescription(const QString &id) const {
    if (id == "user_cache")
        return tr("Clear Chrome, tracker3, Omarchy, yay, mise, pip, and thumbnail caches; prune old tool versions");
    if (id == "mise_update")
        return tr("Upgrade active mise-managed CLI tools to their latest releases");
    if (id == "sys_update")
        return tr("Snapshot root, update keyrings, Omarchy/Arch & AUR packages, remove orphans, and check firmware");
    if (id == "pkg_journal")
        return tr("Clear pacman package cache and vacuum systemd journal (7 days / 50 MB)");
    if (id == "snapshots")
        return tr("Prune older automatic snapshots in selected configs (preserves manual, important, booted & latest)");
    if (id == "trim_health")
        return tr("Run SSD TRIM and verify Btrfs device stats, pacman database, and systemd units");
    return {};
}

QVariantList Backend::tasks() const {
    QVariantList list;
    list.reserve(m_tasks.size());
    for (int i = 0; i < m_tasks.size(); ++i) {
        const auto &t = m_tasks[i];
        QVariantMap map;
        map.insert("index", i);
        map.insert("id", t.id);
        map.insert("title", taskTitle(t.id));
        map.insert("description", taskDescription(t.id));
        map.insert("requiresRoot", t.requiresRoot);
        map.insert("enabled", t.enabled);
        map.insert("status", t.status);
        map.insert("detail", t.detail);
        list.append(map);
    }
    return list;
}

QVariantList Backend::snapperConfigs() const {
    QVariantList list;
    list.reserve(m_snapperConfigs.size());
    for (const auto &c : m_snapperConfigs) {
        QVariantMap map;
        map.insert("name", c.name);
        map.insert("subvolume", c.subvolume);
        map.insert("selected", m_selectedSnapperConfigs.contains(c.name));
        list.append(map);
    }
    return list;
}

bool Backend::snapshotPlanNeedsPrivilege() const {
    for (const QVariant &v : m_snapshotPlanEntries) {
        if (v.toMap().value("mode").toString() == "requires_root")
            return true;
    }
    return false;
}

bool Backend::snapshotPlanReady() const {
    if (m_loadingSnapshotPlan || m_snapshotPlanSnapperMissing || m_selectedSnapperConfigs.isEmpty())
        return false;
    if (m_snapshotPlanEntries.size() != m_selectedSnapperConfigs.size())
        return false;
    for (const QVariant &v : m_snapshotPlanEntries) {
        if (v.toMap().value("mode").toString() != "readable")
            return false;
    }
    return true;
}

bool Backend::isSnapshotTaskEnabled() const {
    const int idx = findTaskIndex(QStringLiteral("snapshots"));
    return idx >= 0 && m_tasks[idx].enabled;
}

bool Backend::hasSelectedTasks() const {
    for (const auto &t : m_tasks)
        if (t.enabled)
            return true;
    return false;
}

int Backend::findTaskIndex(const QString &id) const {
    for (int i = 0; i < m_tasks.size(); ++i)
        if (m_tasks[i].id == id)
            return i;
    return -1;
}

void Backend::setTaskState(const QString &id, const QString &status, const QString &detail) {
    const int idx = findTaskIndex(id);
    if (idx < 0)
        return;
    m_tasks[idx].status = status;
    if (!detail.isEmpty() || status == "idle" || status == "running")
        m_tasks[idx].detail = detail;
    emit tasksChanged();
    updateProgress();
}

void Backend::updateProgress() {
    int total = 0;
    int finished = 0;
    for (const auto &t : m_tasks) {
        if (!t.enabled)
            continue;
        ++total;
        if (t.status == "done" || t.status == "warning" || t.status == "error")
            ++finished;
    }
    const double next = total > 0 ? static_cast<double>(finished) / total : 0.0;
    if (next != m_progress) {
        m_progress = next;
        emit progressChanged();
    }
}

void Backend::appendLog(const QString &line) {
    if (!m_logText.isEmpty())
        m_logText += '\n';
    m_logText += line;
    // Keep log bounded so long pacman outputs stay snappy.
    if (m_logText.size() > 64000)
        m_logText = m_logText.right(48000);
    emit logChanged();
}

void Backend::processOutputLine(const QString &line) {
    if (line == "@@REBOOT_REQUIRED") {
        m_rebootRecommended = true;
        return;
    }
    if (line == "@@SNAPSHOT_PLAN_CHANGED") {
        m_snapshotPlanChangedNotice = true;
        return;
    }
    if (line.startsWith("@@STEP:")) {
        const QStringList parts = line.split(':');
        if (parts.size() >= 3) {
            const QString id = parts[1];
            const QString action = parts[2];
            const QString msg = parts.size() > 3 ? parts.mid(3).join(':') : QString();
            if (action == "START") {
                if (id == "sys_update")
                    m_sysUpdateSucceeded = false;
                setTaskState(id, "running", tr("Running..."));
                m_statusMessage = taskTitle(id);
                emit statusChanged();
            } else if (action == "DONE") {
                if (id == "sys_update")
                    m_sysUpdateSucceeded = true;
                setTaskState(id, "done", msg.isEmpty() ? tr("Completed") : msg);
            } else if (action == "WARN") {
                if (id == "sys_update" && m_phase != 3)
                    m_sysUpdateSucceeded = false;
                setTaskState(id, "warning", msg.isEmpty() ? tr("Completed with warnings") : msg);
            } else if (action == "ERROR") {
                if (id == "sys_update") {
                    m_sysUpdateSucceeded = false;
                    m_rebootRecommended = false;
                }
                setTaskState(id, "error", msg.isEmpty() ? tr("Failed") : msg);
            }
        }
        return;
    }
    appendLog(line);
}

void Backend::refreshStats() {
    if (m_statsProcess.state() != QProcess::NotRunning)
        return;

    m_scanning = true;
    emit statsChanged();

    const QString script = R"sh(
echo "OMARCHY_VERSION=$(omarchy-version 2>/dev/null || echo 'Omarchy')"
echo "KERNEL=$(uname -r)"
official=$(checkupdates 2>/dev/null | wc -l || echo 0)
aur=$(yay -Qua 2>/dev/null | wc -l || echo 0)
echo "UPDATES=$((official + aur))"
cache_bytes=0
for p in \
  "$HOME/.cache/google-chrome/Default/Cache" \
  "$HOME/.cache/google-chrome/Default/Code Cache" \
  "$HOME/.cache/google-chrome-headless" \
  "$HOME/.cache/tracker3" \
  "$HOME/.cache/omarchy/image-selector" \
  "$HOME/.cache/yay" \
  "$HOME/.cache/mise" \
  "$HOME/.cache/thumbnails" \
  "$HOME/.cache/pip" \
  "/var/cache/pacman/pkg"; do
  if [ -d "$p" ]; then
    sz=$(du -sb "$p" 2>/dev/null | awk '{print $1}')
    cache_bytes=$((cache_bytes + ${sz:-0}))
  fi
done
echo "CACHE_BYTES=$cache_bytes"
failed_sys=$(systemctl --failed --no-legend --no-pager 2>/dev/null | wc -l || echo 0)
failed_usr=$(systemctl --user --failed --no-legend --no-pager 2>/dev/null | wc -l || echo 0)
echo "FAILED_UNITS=$((failed_sys + failed_usr))"
orphans=$(pacman -Qdtq 2>/dev/null | wc -l || echo 0)
echo "ORPHANS=$orphans"
if command -v snapper >/dev/null 2>&1; then
  snap_cfgs="$(snapper --csvout list-configs 2>/dev/null | awk -F, 'NR>1 {gsub(/"/, "", $1); gsub(/"/, "", $2); if ($1 ~ /^[A-Za-z0-9._-]+$/) print $1 ":" $2}' | paste -sd ';' -)"
  echo "SNAPPER_CONFIGS=${snap_cfgs}"
else
  echo "SNAPPER_CONFIGS="
fi
)sh";

    m_statsProcess.start("/bin/bash", {"-c", script});
}

void Backend::toggleTask(int index) {
    if (m_running || index < 0 || index >= m_tasks.size())
        return;
    m_tasks[index].enabled = !m_tasks[index].enabled;
    if (!m_tasks[index].enabled) {
        m_tasks[index].status = "idle";
        m_tasks[index].detail.clear();
        if (m_tasks[index].id == "snapshots")
            cancelSnapshotPlan();
    }
    emit tasksChanged();
}

void Backend::toggleAllTasks() {
    if (m_running)
        return;
    cancelSnapshotPlan();
    bool allEnabled = true;
    for (const auto &t : m_tasks) {
        if (!t.enabled) {
            allEnabled = false;
            break;
        }
    }
    for (auto &t : m_tasks) {
        t.enabled = !allEnabled;
        t.status = "idle";
        t.detail.clear();
    }
    emit tasksChanged();
}

void Backend::toggleSnapperConfig(const QString &name) {
    if (m_running)
        return;
    static const QRegularExpression validName(QStringLiteral("^[A-Za-z0-9._-]+$"));
    if (!validName.match(name).hasMatch())
        return;
    const int idx = m_selectedSnapperConfigs.indexOf(name);
    if (idx == -1)
        m_selectedSnapperConfigs.append(name);
    else
        m_selectedSnapperConfigs.removeAt(idx);
    emit snapperChanged();
    if (m_confirmingSnapshots)
        requestSnapshotPlan();
}

void Backend::requestSnapshotPlan(bool keepChangedNotice) {
    m_confirmingSnapshots = true;
    m_snapshotPlanEntries.clear();
    m_snapshotPlanSnapperMissing = false;
    m_snapshotPlanPrivilegedRun = false;
    m_snapshotPlanAuthCancelled = false;
    if (!keepChangedNotice)
        m_snapshotPlanChangedNotice = false;
    if (m_planProcess.state() != QProcess::NotRunning) {
        m_planProcess.kill();
        m_planProcess.waitForFinished(500);
    }
    if (m_selectedSnapperConfigs.isEmpty()) {
        m_loadingSnapshotPlan = false;
        emit snapshotPlanChanged();
        return;
    }
    m_loadingSnapshotPlan = true;
    emit snapshotPlanChanged();
    m_planProcess.start("/bin/bash", {"-c", buildSnapshotPlanScript(m_selectedSnapperConfigs)});
}

void Backend::requestPrivilegedSnapshotPlan() {
    if (m_running || m_loadingSnapshotPlan || m_selectedSnapperConfigs.isEmpty())
        return;

    const QString pkexec = QStandardPaths::findExecutable("pkexec");
    if (pkexec.isEmpty())
        return;

    const QString helper = QString::fromLatin1(kSnapshotPreviewHelper);
    if (!isTrustedHelper(helper)) {
        m_statusMessage = tr("Trusted root preview helper not installed (%1).").arg(helper);
        emit statusChanged();
        return;
    }
    if (!isCompatibleHelper(helper, QString::fromLatin1(kHelperApiVersion))) {
        m_statusMessage = tr("Outdated root preview helper (%1) — reinstall helpers or update systemop.").arg(helper);
        emit statusChanged();
        return;
    }

    const QStringList safeConfigs = sanitizeSnapperConfigs(m_selectedSnapperConfigs);
    if (safeConfigs.isEmpty())
        return;

    if (m_planProcess.state() != QProcess::NotRunning) {
        m_planProcess.kill();
        m_planProcess.waitForFinished(500);
    }

    const QString omarchyShell = QStandardPaths::findExecutable("omarchy-shell");
    if (!omarchyShell.isEmpty()) {
        QProcess::execute(omarchyShell, {
            "-q", "omarchy.polkit", "expect",
            QString("%1 %2").arg(helper, safeConfigs.join(' ')),
            tr("SystemOP needs read-only administrator access to preview Snapper snapshots")
        });
    }

    m_snapshotPlanEntries.clear();
    m_snapshotPlanSnapperMissing = false;
    m_snapshotPlanAuthCancelled = false;
    m_snapshotPlanPrivilegedRun = true;
    m_loadingSnapshotPlan = true;
    emit snapshotPlanChanged();

    QStringList pkexecArgs;
    pkexecArgs.append(helper);
    pkexecArgs.append(safeConfigs);
    m_planProcess.start(pkexec, pkexecArgs);
}

void Backend::cancelSnapshotPlan() {
    const bool wasConfirming = m_confirmingSnapshots || m_loadingSnapshotPlan || m_snapshotPlanChangedNotice;
    m_confirmingSnapshots = false;
    m_loadingSnapshotPlan = false;
    m_snapshotPlanPrivilegedRun = false;
    m_snapshotPlanAuthCancelled = false;
    m_snapshotPlanChangedNotice = false;
    if (m_planProcess.state() != QProcess::NotRunning) {
        m_planProcess.kill();
        m_planProcess.waitForFinished(500);
    }
    if (wasConfirming)
        emit snapshotPlanChanged();
}

void Backend::confirmSnapshotPlan() {
    if (m_running || !snapshotPlanReady())
        return;
    m_approvedSnapshotPlan = sanitizeApprovedSnapshotPlan(m_snapshotPlanEntries);
    if (m_approvedSnapshotPlan.size() != m_selectedSnapperConfigs.size())
        return;
    m_confirmingSnapshots = false;
    m_snapshotPlanChangedNotice = false;
    emit snapshotPlanChanged();
    executeMaintenance();
}

void Backend::clearLog() {
    m_logText.clear();
    emit logChanged();
}

void Backend::retranslate() {
    emit tasksChanged();
    emit statsChanged();
}

QString Backend::formatBytes(qint64 bytes) {
    if (bytes < 0)
        return "—";
    const QLocale locale;
    constexpr double kb = 1024.0;
    constexpr double mb = kb * 1024.0;
    constexpr double gb = mb * 1024.0;
    if (bytes >= gb)
        return locale.toString(bytes / gb, 'f', 1) + " GB";
    if (bytes >= mb)
        return locale.toString(bytes / mb, 'f', 1) + " MB";
    if (bytes >= kb)
        return locale.toString(bytes / kb, 'f', 0) + " KB";
    return locale.toString(bytes) + " B";
}

QStringList Backend::sanitizeSnapperConfigs(const QStringList &configs) {
    QStringList out;
    QSet<QString> seen;
    static const QRegularExpression validName(QStringLiteral("^[A-Za-z0-9._-]+$"));
    for (const QString &raw : configs) {
        const QString name = raw.trimmed();
        if (validName.match(name).hasMatch() && !seen.contains(name)) {
            seen.insert(name);
            out.append(name);
        }
    }
    return out;
}

QVariantList Backend::sanitizeApprovedSnapshotPlan(const QVariantList &entries) {
    QVariantList out;
    QSet<QString> seenCfg;
    static const QRegularExpression validName(QStringLiteral("^[A-Za-z0-9._-]+$"));
    static const QRegularExpression validId(QStringLiteral("^[0-9]+$"));
    for (const QVariant &v : entries) {
        const QVariantMap map = v.toMap();
        if (map.value("mode").toString() != "readable")
            continue;
        const QString cfg = map.value("config").toString().trimmed();
        if (!validName.match(cfg).hasMatch() || seenCfg.contains(cfg))
            continue;
        seenCfg.insert(cfg);
        QStringList ids;
        QSet<QString> seenId;
        for (const QString &rawId : map.value("deleteIds").toStringList()) {
            const QString id = rawId.trimmed();
            if (validId.match(id).hasMatch() && id.toLongLong() > 0 && !seenId.contains(id)) {
                seenId.insert(id);
                ids.append(id);
            }
        }
        std::sort(ids.begin(), ids.end(), [](const QString &a, const QString &b) {
            return a.toLongLong() < b.toLongLong();
        });
        QVariantMap clean;
        clean.insert("config", cfg);
        clean.insert("mode", "readable");
        clean.insert("deleteIds", ids);
        out.append(clean);
    }
    return out;
}

bool Backend::isTrustedHelper(const QString &path) {
    struct stat fileStat {};
    const QByteArray rawPath = QFile::encodeName(path);
    if (::lstat(rawPath.constData(), &fileStat) != 0)
        return false;
    if (!S_ISREG(fileStat.st_mode))
        return false;
    if (fileStat.st_uid != 0 || (fileStat.st_mode & 0022) != 0 || (fileStat.st_mode & 0111) == 0)
        return false;

    const QString dirPath = QFileInfo(path).absolutePath();
    struct stat dirStat {};
    const QByteArray rawDir = QFile::encodeName(dirPath);
    if (::lstat(rawDir.constData(), &dirStat) != 0)
        return false;
    if (!S_ISDIR(dirStat.st_mode))
        return false;
    if (dirStat.st_uid != 0 || (dirStat.st_mode & 0022) != 0)
        return false;
    return true;
}

bool Backend::isCompatibleHelper(const QString &path, const QString &expectedApi) {
    if (!isTrustedHelper(path))
        return false;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;
    static const QRegularExpression apiRe(QStringLiteral("^# SYSTEMOP_HELPER_API=([0-9]+)$"));
    for (int i = 0; i < 20 && !file.atEnd(); ++i) {
        const QString line = QString::fromUtf8(file.readLine()).trimmed();
        const QRegularExpressionMatch match = apiRe.match(line);
        if (match.hasMatch())
            return match.captured(1) == expectedApi;
    }
    return false;
}

QStringList Backend::buildRootMaintenanceArgs(const QStringList &taskIds, const QVariantList &approvedSnapshotPlan) {
    QStringList args;
    if (taskIds.contains("sys_update"))
        args.append(QStringLiteral("--sys-update"));
    if (taskIds.contains("pkg_journal"))
        args.append(QStringLiteral("--pkg-journal"));
    if (taskIds.contains("snapshots")) {
        const QVariantList approved = sanitizeApprovedSnapshotPlan(approvedSnapshotPlan);
        for (const QVariant &v : approved) {
            const QVariantMap entry = v.toMap();
            args.append(QStringLiteral("--snapshots-plan"));
            args.append(QStringLiteral("%1:%2").arg(
                entry.value("config").toString(),
                entry.value("deleteIds").toStringList().join(',')));
        }
    }
    if (taskIds.contains("trim_health"))
        args.append(QStringLiteral("--trim-health"));
    return args;
}

QString Backend::buildSnapshotPlanScript(const QStringList &selectedConfigs) {
    const QStringList safeConfigs = sanitizeSnapperConfigs(selectedConfigs);
    QStringList quoted;
    quoted.reserve(safeConfigs.size());
    for (const QString &c : safeConfigs)
        quoted.append(QStringLiteral("'%1'").arg(c));

    QString script = QStringLiteral("set -u\nSELECTED_CONFIGS=(%1)\n").arg(quoted.join(' '));
    script += R"sh(if ! command -v snapper >/dev/null 2>&1; then
  echo "PLAN_ERROR=snapper_missing"
  exit 0
fi
trim_csv_field() {
  local v="${1:-}"
  v="${v//\"/}"
  v="${v#"${v%%[![:space:]]*}"}"
  v="${v%"${v##*[![:space:]]}"}"
  printf "%s" "$v"
}
extract_snapshot_id() {
  local text="$1"
  local -a ids=()
  local match id first
  while [[ "$text" =~ (^|[[:space:],/=])\.snapshots/([0-9]+)/snapshot([[:space:],/]|$) ]]; do
    match="${BASH_REMATCH[0]}"
    id="${BASH_REMATCH[2]}"
    ids+=("$id")
    text="${text#*"$match"}"
  done
  if [ "${#ids[@]}" -eq 0 ]; then return 1; fi
  first="${ids[0]}"
  for id in "${ids[@]}"; do [ "$id" = "$first" ] || return 2; done
  printf "%s" "$first"
  return 0
}
inspect_mount_snapshot() {
  local target="$1"
  local fsroot="" mnt_opts="" fs_snap="" opt_snap="" rc=0
  MOUNT_SNAP_STATE="unknown"
  MOUNT_SNAP_ID=""
  command -v findmnt >/dev/null 2>&1 || return 0
  if ! fsroot="$(findmnt -n -o FSROOT --target "$target" 2>/dev/null)" || [ -z "$fsroot" ]; then return 0; fi
  if ! mnt_opts="$(findmnt -n -o OPTIONS --target "$target" 2>/dev/null)" || [ -z "$mnt_opts" ]; then return 0; fi
  if [[ "$fsroot" == *".snapshots"* ]]; then
    if fs_snap="$(extract_snapshot_id "$fsroot")"; then :; else rc=$?; [ "$rc" -ne 0 ] && return 0; fi
  fi
  if [[ "$mnt_opts" == *".snapshots"* ]]; then
    if opt_snap="$(extract_snapshot_id "$mnt_opts")"; then :; else rc=$?; [ "$rc" -ne 0 ] && return 0; fi
  fi
  if [ -n "$fs_snap" ] && [ -n "$opt_snap" ] && [ "$fs_snap" != "$opt_snap" ]; then return 0; fi
  if [ -n "$fs_snap" ]; then MOUNT_SNAP_ID="$fs_snap"; MOUNT_SNAP_STATE="snapshot"
  elif [ -n "$opt_snap" ]; then MOUNT_SNAP_ID="$opt_snap"; MOUNT_SNAP_STATE="snapshot"
  else MOUNT_SNAP_STATE="normal"; fi
}
detect_booted_snapshot() {
  local cmdline="" cmd_snap="" rc=0
  BOOT_STATE="unknown"
  BOOTED_SNAP=""
  if [ ! -r /proc/cmdline ]; then return 0; fi
  if ! cmdline="$(cat /proc/cmdline 2>/dev/null)" || [ -z "$cmdline" ]; then return 0; fi
  inspect_mount_snapshot "/"
  if [ "$MOUNT_SNAP_STATE" = "unknown" ]; then return 0; fi
  if [[ "$cmdline" == *".snapshots"* ]]; then
    if cmd_snap="$(extract_snapshot_id "$cmdline")"; then :; else rc=$?; [ "$rc" -ne 0 ] && return 0; fi
  fi
  if [ -n "$cmd_snap" ] && [ -n "$MOUNT_SNAP_ID" ] && [ "$cmd_snap" != "$MOUNT_SNAP_ID" ]; then return 0; fi
  if [ -n "$cmd_snap" ]; then BOOTED_SNAP="$cmd_snap"; BOOT_STATE="snapshot"
  elif [ -n "$MOUNT_SNAP_ID" ]; then BOOTED_SNAP="$MOUNT_SNAP_ID"; BOOT_STATE="snapshot"
  else BOOT_STATE="normal"; fi
}
lookup_config_subvol() {
  local target_cfg="$1"
  local configs_csv="$2"
  local header="" raw_cfg="" raw_subvol="" c_name="" s_val=""
  header="$(printf "%s\n" "$configs_csv" | head -n 1 | tr -d '\"[:space:]' | tr '[:upper:]' '[:lower:]')"
  [[ "$header" == config,subvolume* ]] || return 2
  while IFS=, read -r raw_cfg raw_subvol _; do
    c_name="$(trim_csv_field "$raw_cfg")"
    if [ -z "$c_name" ]; then
      [ -n "$(trim_csv_field "${raw_subvol:-}")" ] && return 2
      continue
    fi
    if [ "$c_name" = "$target_cfg" ]; then
      s_val="$(trim_csv_field "${raw_subvol:-}")"
      [ -n "$s_val" ] && [[ "$s_val" == /* ]] || return 2
      while [ "$s_val" != "/" ] && [[ "$s_val" == */ ]]; do s_val="${s_val%/}"; done
      printf "%s" "$s_val"
      return 0
    fi
  done < <(printf "%s\n" "$configs_csv" | tail -n +2)
  return 1
}
list_configs_out=""
list_configs_ok=0
if list_configs_out="$(snapper --csvout list-configs 2>/dev/null)"; then list_configs_ok=1; fi
detect_booted_snapshot
for cfg in "${SELECTED_CONFIGS[@]}"; do
  if [ "$list_configs_ok" -ne 1 ]; then
    echo "PLAN_CFG=${cfg}|requires_root|"
    continue
  fi
  if ! subvol="$(lookup_config_subvol "$cfg" "$list_configs_out")"; then
    echo "PLAN_CFG=${cfg}|error||unknown_subvol"
    continue
  fi
  if [ "$subvol" = "/" ] && [ "$BOOT_STATE" = "unknown" ]; then
    echo "PLAN_CFG=${cfg}|requires_root|${subvol}"
    continue
  fi
  cfg_snap=""
  if [ "$subvol" != "/" ]; then
    inspect_mount_snapshot "$subvol"
    if [ "$MOUNT_SNAP_STATE" = "unknown" ]; then
      echo "PLAN_CFG=${cfg}|requires_root|${subvol}"
      continue
    fi
    cfg_snap="$MOUNT_SNAP_ID"
  fi
  if out="$(snapper --csvout -c "$cfg" list --columns number,active,default,cleanup,userdata 2>/dev/null)"; then
    header="$(printf "%s\n" "$out" | head -n 1 | tr -d '\"[:space:]' | tr '[:upper:]' '[:lower:]')"
    if [ "$header" != "number,active,default,cleanup,userdata" ]; then
      echo "PLAN_CFG=${cfg}|error|${subvol}|list_failed"
      continue
    fi
    auto_ids=()
    manual_count=0
    protected_count=0
    while IFS=, read -r raw_id raw_active raw_default raw_cleanup raw_userdata; do
      id="$(trim_csv_field "$raw_id")"
      [[ "$id" =~ ^[0-9]+$ ]] && [ "$id" -gt 0 ] || continue
      active="$(trim_csv_field "${raw_active:-}" | tr '[:upper:]' '[:lower:]')"
      is_default="$(trim_csv_field "${raw_default:-}" | tr '[:upper:]' '[:lower:]')"
      cleanup="$(trim_csv_field "${raw_cleanup:-}")"
      userdata="${raw_userdata:-}"
      if [ "$active" = "yes" ] || [ "$active" = "true" ] || [ "$active" = "1" ] ||
         [ "$is_default" = "yes" ] || [ "$is_default" = "true" ] || [ "$is_default" = "1" ]; then
        protected_count=$((protected_count + 1))
        continue
      fi
      if [ "$subvol" = "/" ] && [ "$BOOT_STATE" = "snapshot" ] && [ "$id" = "$BOOTED_SNAP" ]; then
        protected_count=$((protected_count + 1))
        continue
      fi
      if [ -n "$cfg_snap" ] && [ "$id" = "$cfg_snap" ]; then
        protected_count=$((protected_count + 1))
        continue
      fi
      if [ "$cleanup" != "number" ] && [ "$cleanup" != "timeline" ]; then
        manual_count=$((manual_count + 1))
        continue
      fi
      cleaned_ud="${userdata//\"/}"
      if [[ ",${cleaned_ud}," =~ ,[[:space:]]*important=yes[[:space:]]*, ]]; then
        manual_count=$((manual_count + 1))
        continue
      fi
      auto_ids+=("$id")
    done < <(printf "%s\n" "$out" | tail -n +2)
    if [ "${#auto_ids[@]}" -gt 0 ]; then
      mapfile -t auto_ids < <(printf "%s\n" "${auto_ids[@]}" | sort -n)
    fi
    count=${#auto_ids[@]}
    latest_auto=""
    del_csv=""
    preserved=$((manual_count + protected_count))
    if [ "$count" -ge 1 ]; then
      latest_auto="${auto_ids[$((count-1))]}"
      preserved=$((preserved + 1))
    fi
    if [ "$count" -gt 1 ]; then
      del_csv="$(IFS=,; echo "${auto_ids[*]:0:$((count-1))}")"
    fi
    echo "PLAN_CFG=${cfg}|readable|${del_csv}|${preserved}|${manual_count}|${latest_auto}|${subvol}"
  else
    echo "PLAN_CFG=${cfg}|requires_root|${subvol}"
  fi
done
)sh";
    return script;
}

QString Backend::buildUserScript(const QStringList &taskIds) {
    QString script = "set -u\n";
    if (taskIds.contains("user_cache")) {
        script += R"sh(
echo "@@STEP:user_cache:START"
# Clean Chrome disk and code caches without touching ~/.config/google-chrome profiles or sessions.
rm -rf "$HOME/.cache/google-chrome/Default/Cache"/* \
       "$HOME/.cache/google-chrome/Default/Code Cache"/* \
       "$HOME/.cache/google-chrome-headless"/* 2>/dev/null || true
# If no visible Chrome windows are open, quietly restart hidden keep-alive Chrome so unlinked cache FDs release.
if command -v omarchy-restart-browser >/dev/null 2>&1; then
  chrome_windows=0
  if command -v hyprctl >/dev/null 2>&1; then
    chrome_windows=$(hyprctl clients -j 2>/dev/null | grep -ic '"class": *"google-chrome' || true)
  fi
  if [ "${chrome_windows:-0}" -eq 0 ]; then
    omarchy-restart-browser --quiet 2>/dev/null || true
  fi
fi
# Clean tracker3, Omarchy image-selector thumbnails, stale keybinding temp files, thumbnails, pip, and yay caches.
rm -rf "$HOME/.cache/tracker3"/* \
       "$HOME/.cache/omarchy/image-selector"/* \
       "$HOME/.cache/thumbnails"/* \
       "$HOME/.cache/pip"/* 2>/dev/null || true
if [ -d "$HOME/.cache/omarchy" ]; then
  find "$HOME/.cache/omarchy" -maxdepth 1 -type f -name 'keybindings.*' ! -name '*.records' -delete 2>/dev/null || true
fi
if [ -d "$HOME/.cache/yay" ]; then
  find "$HOME/.cache/yay" -mindepth 1 -maxdepth 1 -type d -exec rm -rf {} + 2>/dev/null || true
fi
if command -v mise >/dev/null 2>&1; then
  mise cache clear 2>&1 || true
  # Only prune tools managed by Omarchy's default toolset so personal tools (like java) stay intact.
  mapfile -t omarchy_tools < <(mise ls --installed 2>/dev/null | awk '/omarchy-tools\.toml/ {print $1}' | sort -u)
  if [ "${#omarchy_tools[@]}" -gt 0 ]; then
    mise prune -y "${omarchy_tools[@]}" 2>&1 || true
  fi
fi
echo "@@STEP:user_cache:DONE:Caches cleared"
)sh";
    }
    if (taskIds.contains("mise_update")) {
        script += R"sh(
echo "@@STEP:mise_update:START"
if command -v omarchy-update-mise >/dev/null 2>&1; then
  if omarchy-update-mise 2>&1; then
    echo "@@STEP:mise_update:DONE:Tools up to date"
  else
    echo "@@STEP:mise_update:WARN:Some tools failed to update"
  fi
elif command -v mise >/dev/null 2>&1; then
  if MISE_MINIMUM_RELEASE_AGE=0 mise up 2>&1; then
    echo "@@STEP:mise_update:DONE:Tools up to date"
  else
    echo "@@STEP:mise_update:WARN:Some tools failed to update"
  fi
else
  echo "@@STEP:mise_update:DONE:mise not installed"
fi
)sh";
    }
    return script;
}

QString Backend::buildPostUpdateScript() {
    return R"sh(set -u
# Run post-update user steps: AUR updates (skipping repo-origin foreign packages),
# pending Omarchy migrations, final boot verification, bar badge clear, and reboot check.
unset GOROOT GOBIN
is_repo_origin() {
  local validated="$1" packager="$2"
  if [ "$validated" != "None" ]; then return 0; fi
  case "${packager,,}" in
    "omarchy "*|"omarchy<"*|*@omarchy.org\>|"arch linux"*|*@archlinux.org\>|*@archlinuxarm.org\>) return 0 ;;
  esac
  return 1
}
is_trusted_helper() {
  local path="$1" dir owner mode
  [ -f "$path" ] && [ ! -L "$path" ] && [ -x "$path" ] || return 1
  owner="$(stat -c '%u' "$path" 2>/dev/null || echo '')"
  mode="$(stat -c '%a' "$path" 2>/dev/null || echo '')"
  [ "$owner" = "0" ] && [[ "$mode" =~ ^[0-7]+$ ]] && [ "$((8#$mode & 022))" -eq 0 ] || return 1
  dir="$(dirname "$path")"
  [ -d "$dir" ] && [ ! -L "$dir" ] || return 1
  owner="$(stat -c '%u' "$dir" 2>/dev/null || echo '')"
  mode="$(stat -c '%a' "$dir" 2>/dev/null || echo '')"
  [ "$owner" = "0" ] && [[ "$mode" =~ ^[0-7]+$ ]] && [ "$((8#$mode & 022))" -eq 0 ] || return 1
  return 0
}
is_compatible_helper() {
  local path="$1" expected="$2" header_api reported_api
  header_api="$(head -n 20 "$path" 2>/dev/null | sed -n 's/^# SYSTEMOP_HELPER_API=\([0-9][0-9]*\)$/\1/p' | head -n 1)"
  [ "$header_api" = "$expected" ] || return 1
  reported_api="$("$path" --api-version 2>/dev/null || true)"
  [ "$reported_api" = "$expected" ]
}
post_log="$(mktemp)"
cleanup_post_update() {
  if [ -n "${post_log:-}" ]; then
    rm -f -- "$post_log" 2>/dev/null || true
    post_log=""
  fi
}
trap cleanup_post_update EXIT
post_ok=1
post_notes=()
ran_post_changes=0
if command -v yay >/dev/null 2>&1; then
  foreign_info="$(COLUMNS=0 LC_ALL=C pacman -Qmi 2>/dev/null || true)"
  if [ -n "$foreign_info" ]; then
    pkg_name=""; pkg_packager=""; pkg_reason=""; pkg_validated=""
    eligible_explicit=(); skipped_repo=()
    record_foreign_pkg() {
      [ -n "$pkg_name" ] || return 0
      if is_repo_origin "$pkg_validated" "$pkg_packager"; then
        skipped_repo+=("$pkg_name")
      elif [ "$pkg_reason" = "Explicitly installed" ]; then
        eligible_explicit+=("$pkg_name")
      fi
      pkg_name=""; pkg_packager=""; pkg_reason=""; pkg_validated=""
    }
    while IFS= read -r line; do
      if [ -z "$line" ]; then
        record_foreign_pkg
      elif [[ "$line" =~ ^(Name|Packager|Install\ Reason|Validated\ By)[[:space:]]+:[[:space:]]*(.*)$ ]]; then
        case "${BASH_REMATCH[1]}" in
          Name) record_foreign_pkg; pkg_name="${BASH_REMATCH[2]}" ;;
          Packager) pkg_packager="${BASH_REMATCH[2]}" ;;
          "Install Reason") pkg_reason="${BASH_REMATCH[2]}" ;;
          "Validated By") pkg_validated="${BASH_REMATCH[2]}" ;;
        esac
      fi
    done <<< "$foreign_info"
    record_foreign_pkg
    if [ "${#eligible_explicit[@]}" -gt 0 ]; then
      skipped_list=""
      if [ "${#skipped_repo[@]}" -gt 0 ]; then
        skipped_list="$(IFS=,; printf "%s" "${skipped_repo[*]}")"
        echo "Skipping repo-origin foreign packages for AUR: ${skipped_repo[*]}"
      fi
      if ! command -v omarchy-pkg-aur-accessible >/dev/null 2>&1 || omarchy-pkg-aur-accessible 2>/dev/null; then
        ignore_pkgs="gcc14,gcc14-libs${skipped_list:+,$skipped_list}"
        if yay -Qua --ignore "$ignore_pkgs" >/dev/null 2>&1; then
          echo "Updating AUR packages..."
          ran_post_changes=1
          env LC_ALL=C yay -Sua --noconfirm --cleanafter --sudo pkexec --ignore "$ignore_pkgs" 2>&1 | tee -a "$post_log"
          aur_rc="${PIPESTATUS[0]}"
          if [ "$aur_rc" -ne 0 ]; then
            echo "AUR upgrade failed"
            post_ok=0
            post_notes+=("AUR upgrade failed")
          fi
        fi
      else
        echo "AUR is currently unavailable — skipping AUR updates"
        post_ok=0
        post_notes+=("AUR unavailable")
      fi
    fi
  fi
fi
if command -v omarchy-migrate >/dev/null 2>&1; then
  if omarchy-migrate --pending >/dev/null 2>&1; then
    if command -v omarchy-restart-shell >/dev/null 2>&1; then
      omarchy-restart-shell 2>&1 || true
    fi
    echo "Running pending Omarchy migrations..."
    ran_post_changes=1
    omarchy-migrate 2>&1 | tee -a "$post_log"
    mig_rc="${PIPESTATUS[0]}"
    if [ "$mig_rc" -ne 0 ]; then
      echo "Omarchy migrations failed"
      post_ok=0
      post_notes+=("migrations failed")
    fi
  fi
fi
boot_verified=1
if [ "$ran_post_changes" -eq 1 ]; then
  if [ -f "$post_log" ] && grep -Eq '(^omarchy-boot-(rebuild: pacman install|sync-initcpio: pacman) hook failed|^Boot hook .+ failed \(|^mkinitcpio failed for kernel )' "$post_log"; then
    echo "Detected boot hook failure during post-update step"
    boot_verified=0
  fi
  if [ "$boot_verified" -eq 1 ]; then
    helper="/usr/lib/systemop/systemop-maintenance"
    if ! is_trusted_helper "$helper" || ! is_compatible_helper "$helper" "4"; then
      echo "Trusted root maintenance helper missing or outdated ($helper)"
      boot_verified=0
    else
      echo "Verifying final boot state..."
      if command -v omarchy-shell >/dev/null 2>&1; then
        omarchy-shell -q omarchy.polkit expect "$helper --verify-boot" 'SystemOP needs administrator access to verify the boot configuration after updates' >/dev/null 2>&1 || true
      fi
      if ! pkexec "$helper" --verify-boot; then
        echo "Final boot verification failed"
        boot_verified=0
      fi
    fi
  fi
fi
if [ "$boot_verified" -ne 1 ]; then
  echo "@@STEP:sys_update:ERROR:Boot verification failed — do not reboot"
  exit 1
fi
if [ "$post_ok" -eq 1 ]; then
  if command -v omarchy-shell >/dev/null 2>&1; then
    omarchy-shell -q omarchy.system-update clear 2>/dev/null || true
  fi
else
  IFS=", "; echo "@@STEP:sys_update:WARN:System updated; ${post_notes[*]}"
fi
running_kernel="$(uname -r)"
reboot_needed=0
if [ ! -f "/usr/lib/modules/$running_kernel/modules.builtin" ] || ! pacman -Qo -- "/usr/lib/modules/$running_kernel/modules.builtin" >/dev/null 2>&1; then
  reboot_needed=1
elif [ -f "$HOME/.local/state/omarchy/reboot-required" ]; then
  reboot_needed=1
else
  while IFS= read -r hypr_pid; do
    [ -n "$hypr_pid" ] || continue
    if [[ "$(readlink "/proc/$hypr_pid/exe" 2>/dev/null || true)" == *"(deleted)"* ]]; then
      reboot_needed=1
      break
    fi
  done < <(pgrep -x Hyprland 2>/dev/null || true)
fi
if [ "$reboot_needed" -eq 1 ]; then
  echo "@@REBOOT_REQUIRED"
fi
)sh";
}

void Backend::startMaintenance() {
    if (m_running || !hasSelectedTasks())
        return;
    if (isSnapshotTaskEnabled() && !m_confirmingSnapshots) {
        requestSnapshotPlan();
        return;
    }
    executeMaintenance();
}

void Backend::executeMaintenance() {
    if (m_running || !hasSelectedTasks())
        return;
    m_confirmingSnapshots = false;
    emit snapshotPlanChanged();

    m_running = true;
    m_cancelled = false;
    m_rebootRecommended = false;
    m_runPostUpdate = false;
    m_sysUpdateSucceeded = false;
    m_phase = 0;
    m_progress = 0.0;
    m_outputBuffer.clear();
    m_logText.clear();
    m_freedSpaceText.clear();
    m_beforeAvailBytes = m_diskAvailBytes;

    QStringList userIds;
    m_pendingRootIds.clear();
    for (auto &t : m_tasks) {
        if (t.enabled) {
            t.status = "idle";
            t.detail.clear();
            if (t.requiresRoot) {
                m_pendingRootIds.append(t.id);
                if (t.id == "sys_update")
                    m_runPostUpdate = true;
            } else {
                userIds.append(t.id);
            }
        } else {
            t.status = "skipped";
            t.detail.clear();
        }
    }

    emit runningChanged();
    emit tasksChanged();
    emit progressChanged();
    emit logChanged();
    emit statsChanged();

    if (!userIds.isEmpty()) {
        m_phase = 1;
        m_statusMessage = tr("Running user maintenance...");
        emit statusChanged();
        m_workerProcess.start("/bin/bash", {"-c", buildUserScript(userIds)});
    } else {
        runNextPhase();
    }
}

void Backend::runNextPhase() {
    if (m_pendingRootIds.isEmpty()) {
        finishMaintenance(false);
        return;
    }

    const QString pkexec = QStandardPaths::findExecutable("pkexec");
    if (pkexec.isEmpty()) {
        for (const QString &id : m_pendingRootIds)
            setTaskState(id, "error", tr("pkexec not found"));
        finishMaintenance(false, tr("pkexec is required for administrator tasks."));
        return;
    }

    const QString helper = QString::fromLatin1(kMaintenanceHelper);
    if (!isTrustedHelper(helper)) {
        for (const QString &id : m_pendingRootIds)
            setTaskState(id, "error", tr("Trusted root helper not installed"));
        finishMaintenance(false, tr("Trusted root maintenance helper missing (%1).").arg(helper));
        return;
    }
    if (!isCompatibleHelper(helper, QString::fromLatin1(kHelperApiVersion))) {
        for (const QString &id : m_pendingRootIds)
            setTaskState(id, "error", tr("Outdated root helper"));
        finishMaintenance(false, tr("Outdated root maintenance helper (%1) — reinstall helpers or update systemop.").arg(helper));
        return;
    }

    const QStringList helperArgs = buildRootMaintenanceArgs(m_pendingRootIds, m_approvedSnapshotPlan);
    if (helperArgs.isEmpty()) {
        finishMaintenance(false);
        return;
    }

    const QString updateLock = m_pendingRootIds.contains("sys_update")
        ? QStandardPaths::findExecutable("omarchy-update-lock")
        : QString();
    if (!updateLock.isEmpty()) {
        if (QProcess::execute(updateLock, {"run", "/usr/bin/true"}) != 0) {
            setTaskState("sys_update", "error", tr("Another Omarchy update is already running"));
            finishMaintenance(false, tr("Another Omarchy update is already running."));
            return;
        }
    }

    const QString omarchyShell = QStandardPaths::findExecutable("omarchy-shell");
    if (!omarchyShell.isEmpty()) {
        QProcess::execute(omarchyShell, {
            "-q", "omarchy.polkit", "expect",
            QString("%1 %2").arg(helper, helperArgs.join(' ')),
            tr("SystemOP needs administrator access to run system maintenance")
        });
    }

    m_phase = 2;
    m_statusMessage = tr("Waiting for administrator authentication...");
    emit statusChanged();

    QStringList pkexecArgs;
    pkexecArgs.append(helper);
    pkexecArgs.append(helperArgs);
    if (!updateLock.isEmpty()) {
        QStringList lockArgs;
        lockArgs.append(QStringLiteral("run"));
        lockArgs.append(pkexec);
        lockArgs.append(pkexecArgs);
        m_workerProcess.start(updateLock, lockArgs);
    } else {
        m_workerProcess.start(pkexec, pkexecArgs);
    }
}

void Backend::runPostUpdatePhase() {
    m_phase = 3;
    m_statusMessage = tr("Finalizing AUR, migrations, and status checks...");
    emit statusChanged();
    const QString updateLock = QStandardPaths::findExecutable("omarchy-update-lock");
    if (!updateLock.isEmpty()) {
        m_workerProcess.start(updateLock, {"run", "/bin/bash", "-c", buildPostUpdateScript()});
    } else {
        m_workerProcess.start("/bin/bash", {"-c", buildPostUpdateScript()});
    }
}

void Backend::cancelMaintenance() {
    if (!m_running)
        return;
    m_cancelled = true;
    m_statusMessage = tr("Cancelling...");
    emit statusChanged();
    if (m_workerProcess.state() != QProcess::NotRunning) {
        m_workerProcess.terminate();
        if (!m_workerProcess.waitForFinished(1500))
            m_workerProcess.kill();
    }
}

void Backend::finishMaintenance(bool cancelled, const QString &errorMsg) {
    m_running = false;
    m_phase = 0;

    if (cancelled) {
        for (auto &t : m_tasks)
            if (t.status == "running")
                t.status = "idle";
        m_statusMessage = tr("Maintenance cancelled.");
    } else if (!errorMsg.isEmpty()) {
        m_statusMessage = errorMsg;
    } else {
        bool anyError = false;
        for (const auto &t : m_tasks)
            if (t.status == "error")
                anyError = true;
        if (anyError)
            m_statusMessage = tr("Maintenance finished with errors.");
        else if (m_rebootRecommended)
            m_statusMessage = tr("System is clean and up to date. Reboot recommended.");
        else
            m_statusMessage = tr("System is clean and up to date.");
    }

    emit runningChanged();
    emit tasksChanged();
    emit statusChanged();
    refreshStats();
    if (!cancelled && m_snapshotPlanChangedNotice && isSnapshotTaskEnabled()) {
        requestSnapshotPlan(true);
    }
}
