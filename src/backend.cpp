#include "backend.h"

#include <algorithm>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTemporaryFile>
#include <QVariantMap>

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
        cleanupPlanScriptFile();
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

        if (m_phase == 2)
            cleanupRootScriptFile();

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
            finishMaintenance(false, tr("Maintenance process terminated unexpectedly."));
            return;
        }

        if (m_phase == 1 && !m_pendingRootIds.isEmpty()) {
            runNextPhase();
        } else if (m_phase == 2 && m_runPostUpdate) {
            runPostUpdatePhase();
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
    cleanupPlanScriptFile();
    cleanupRootScriptFile();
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
        if (v.toMap().value("mode").toString() != "readable")
            return true;
    }
    return false;
}

bool Backend::snapshotPlanReady() const {
    if (m_loadingSnapshotPlan || m_snapshotPlanSnapperMissing || m_selectedSnapperConfigs.isEmpty())
        return false;
    if (m_snapshotPlanEntries.size() != m_selectedSnapperConfigs.size())
        return false;
    return !snapshotPlanNeedsPrivilege();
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
                setTaskState(id, "running", tr("Running..."));
                m_statusMessage = taskTitle(id);
                emit statusChanged();
            } else if (action == "DONE") {
                setTaskState(id, "done", msg.isEmpty() ? tr("Completed") : msg);
            } else if (action == "WARN") {
                setTaskState(id, "warning", msg.isEmpty() ? tr("Completed with warnings") : msg);
            } else if (action == "ERROR") {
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
  snap_cfgs="$(snapper --csvout list-configs 2>/dev/null | awk -F, 'NR>1 && $1 ~ /^[A-Za-z0-9._-]+$/ {print $1 ":" $2}' | paste -sd ';' -)"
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

void Backend::cleanupPlanScriptFile() {
    if (!m_planScriptPath.isEmpty()) {
        QFile::remove(m_planScriptPath);
        m_planScriptPath.clear();
    }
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
    cleanupPlanScriptFile();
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

    if (m_planProcess.state() != QProcess::NotRunning) {
        m_planProcess.kill();
        m_planProcess.waitForFinished(500);
    }
    cleanupPlanScriptFile();

    QTemporaryFile tempFile(QDir::tempPath() + "/systemop-plan-XXXXXX.sh");
    tempFile.setAutoRemove(false);
    if (!tempFile.open())
        return;
    tempFile.write(buildSnapshotPlanScript(m_selectedSnapperConfigs).toUtf8());
    tempFile.flush();
    m_planScriptPath = tempFile.fileName();
    tempFile.close();

    const QString omarchyShell = QStandardPaths::findExecutable("omarchy-shell");
    if (!omarchyShell.isEmpty()) {
        QProcess::execute(omarchyShell, {
            "-q", "omarchy.polkit", "expect",
            QString("/bin/bash %1").arg(m_planScriptPath),
            tr("SystemOP needs read-only administrator access to preview Snapper snapshots")
        });
    }

    m_snapshotPlanEntries.clear();
    m_snapshotPlanSnapperMissing = false;
    m_snapshotPlanAuthCancelled = false;
    m_snapshotPlanPrivilegedRun = true;
    m_loadingSnapshotPlan = true;
    emit snapshotPlanChanged();
    m_planProcess.start(pkexec, {"/bin/bash", m_planScriptPath});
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
    cleanupPlanScriptFile();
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
booted_snap="$(sed -n 's#.*rootflags=[^ ]*subvol=[^ ,]*/\.snapshots/\([0-9]*\)/snapshot.*#\1#p' /proc/cmdline 2>/dev/null || true)"
for cfg in "${SELECTED_CONFIGS[@]}"; do
  subvol="$(snapper --csvout list-configs 2>/dev/null | awk -F, -v c="$cfg" 'NR>1 && $1==c {print $2; exit}')"
  if out="$(snapper --csvout -c "$cfg" list --columns number,cleanup,userdata 2>/dev/null)"; then
    auto_ids=()
    manual_count=0
    booted_preserved=0
    while IFS=, read -r raw_id raw_cleanup raw_userdata; do
      id="${raw_id//\"/}"
      id="${id//[[:space:]]/}"
      [[ "$id" =~ ^[0-9]+$ ]] && [ "$id" -gt 0 ] || continue
      cleanup="${raw_cleanup//\"/}"
      cleanup="${cleanup//[[:space:]]/}"
      userdata="${raw_userdata:-}"
      if [ "$subvol" = "/" ] && [ -n "$booted_snap" ] && [ "$id" = "$booted_snap" ]; then
        booted_preserved=$((booted_preserved + 1))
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
    preserved=$((manual_count + booted_preserved))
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

QString Backend::buildRootScript(const QStringList &taskIds, const QVariantList &approvedSnapshotPlan) {
    QString script = "set -u\n";
    if (taskIds.contains("sys_update")) {
        script += R"sh(
echo "@@STEP:sys_update:START"
# Take a fresh pre-update snapshot before upgrading packages, matching omarchy-update.
if command -v snapper >/dev/null 2>&1; then
  if snapper --csvout list-configs 2>/dev/null | awk -F, 'NR>1 {print $1}' | grep -qx 'root'; then
    desc="$(/usr/share/omarchy/bin/omarchy-version 2>/dev/null || echo systemop)"
    new_snap="$(snapper -c root create -c number -d "$desc" -p 2>&1 || true)"
    [ -n "$new_snap" ] && echo "Created pre-update snapshot #$new_snap ($desc)"
  fi
fi

# Refresh keyrings first and verify Omarchy's signing key before the full transaction.
keyrings=(archlinux-keyring)
if pacman -Qq omarchy-keyring >/dev/null 2>&1; then
  keyrings=(omarchy-keyring archlinux-keyring)
fi
pacman -Sy --needed --noconfirm "${keyrings[@]}" 2>&1 || true
if pacman -Qq omarchy-keyring >/dev/null 2>&1; then
  pacman-key --list-keys 40DFB630FF42BCFFB047046CF0134EE680CAC571 >/dev/null 2>&1 || true
fi

# Run the full system upgrade through Omarchy's shielded transaction convention.
scope=()
if [ -d /run/systemd/system ] && [ ! -L /run/systemd/system ] && command -v systemd-run >/dev/null 2>&1; then
  scope=(systemd-run --scope --quiet --collect)
fi
if env OMARCHY_UPDATE_PACMAN=1 "${scope[@]}" pacman -Syu --noconfirm --overwrite '/usr/share/omarchy/*' 2>&1; then
  # Clean up any orphaned packages left behind after updates.
  mapfile -t orphans < <(pacman -Qdtq 2>/dev/null || true)
  orphan_note=""
  if [ "${#orphans[@]}" -gt 0 ]; then
    echo "Removing orphan packages: ${orphans[*]}"
    if pacman -Rns --noconfirm "${orphans[@]}" 2>&1; then
      orphan_note=" · ${#orphans[@]} orphan(s) removed"
    fi
  fi
  if command -v fwupdmgr >/dev/null 2>&1; then
    fwupdmgr refresh --force 2>&1 || true
    fwupdmgr get-updates --no-unreported-check 2>&1 || true
  fi
  echo "@@STEP:sys_update:DONE:System up to date${orphan_note}"
else
  echo "@@STEP:sys_update:ERROR:pacman upgrade failed"
fi
)sh";
    }
    if (taskIds.contains("pkg_journal")) {
        script += R"sh(
echo "@@STEP:pkg_journal:START"
if command -v paccache >/dev/null 2>&1; then
  paccache -rk0 2>&1 || true
  paccache -ruk0 2>&1 || true
fi
if [ -d /var/cache/pacman/pkg ]; then
  find /var/cache/pacman/pkg -maxdepth 1 -type d -name 'download-*' -exec rm -rf {} + 2>/dev/null || true
fi
journalctl --vacuum-time=7d --vacuum-size=50M 2>&1 || true
echo "@@STEP:pkg_journal:DONE:Cache & journal cleared"
)sh";
    }
    if (taskIds.contains("snapshots")) {
        const QVariantList approved = sanitizeApprovedSnapshotPlan(approvedSnapshotPlan);
        QStringList specs;
        specs.reserve(approved.size());
        for (const QVariant &v : approved) {
            const QVariantMap entry = v.toMap();
            specs.append(QStringLiteral("'%1:%2'").arg(
                entry.value("config").toString(),
                entry.value("deleteIds").toStringList().join(',')));
        }

        script += QStringLiteral("\necho \"@@STEP:snapshots:START\"\nAPPROVED_ENTRIES=(%1)\n").arg(specs.join(' '));
        script += R"sh(if command -v snapper >/dev/null 2>&1; then
  if [ "${#APPROVED_ENTRIES[@]}" -eq 0 ]; then
    echo "@@SNAPSHOT_PLAN_CHANGED"
    echo "@@STEP:snapshots:WARN:No approved snapshot plan — review required"
  else
    deleted_total=0
    failed_total=0
    preserved_total=0
    list_failed=0
    plan_changed=0
    sync_failed=0
    booted_snap="$(sed -n 's#.*rootflags=[^ ]*subvol=[^ ,]*/\.snapshots/\([0-9]*\)/snapshot.*#\1#p' /proc/cmdline 2>/dev/null || true)"
    for spec in "${APPROVED_ENTRIES[@]}"; do
      cfg="${spec%%:*}"
      approved_csv="${spec#*:}"
      subvol="$(snapper --csvout list-configs 2>/dev/null | awk -F, -v c="$cfg" 'NR>1 && $1==c {print $2; exit}')"
      if ! snap_out="$(snapper --csvout -c "$cfg" list --columns number,cleanup,userdata 2>&1)"; then
        echo "Config $cfg: failed to list snapshots: $snap_out"
        list_failed=$((list_failed + 1))
        continue
      fi
      auto_ids=()
      cfg_preserved=0
      while IFS=, read -r raw_id raw_cleanup raw_userdata; do
        id="${raw_id//\"/}"
        id="${id//[[:space:]]/}"
        [[ "$id" =~ ^[0-9]+$ ]] && [ "$id" -gt 0 ] || continue
        cleanup="${raw_cleanup//\"/}"
        cleanup="${cleanup//[[:space:]]/}"
        userdata="${raw_userdata:-}"
        if [ "$subvol" = "/" ] && [ -n "$booted_snap" ] && [ "$id" = "$booted_snap" ]; then
          cfg_preserved=$((cfg_preserved + 1))
          continue
        fi
        if [ "$cleanup" != "number" ] && [ "$cleanup" != "timeline" ]; then
          cfg_preserved=$((cfg_preserved + 1))
          continue
        fi
        cleaned_ud="${userdata//\"/}"
        if [[ ",${cleaned_ud}," =~ ,[[:space:]]*important=yes[[:space:]]*, ]]; then
          cfg_preserved=$((cfg_preserved + 1))
          continue
        fi
        auto_ids+=("$id")
      done < <(printf "%s\n" "$snap_out" | tail -n +2)
      if [ "${#auto_ids[@]}" -gt 0 ]; then
        mapfile -t auto_ids < <(printf "%s\n" "${auto_ids[@]}" | sort -n)
      fi
      count=${#auto_ids[@]}
      current_csv=""
      if [ "$count" -ge 1 ]; then
        cfg_preserved=$((cfg_preserved + 1))
      fi
      if [ "$count" -gt 1 ]; then
        current_csv="$(IFS=,; echo "${auto_ids[*]:0:$((count-1))}")"
      fi
      preserved_total=$((preserved_total + cfg_preserved))
      if [ "$current_csv" != "$approved_csv" ]; then
        echo "Config $cfg: snapshot plan changed before deletion (approved: ${approved_csv:-none}, current: ${current_csv:-none})"
        plan_changed=1
      fi
    done
    if [ "$list_failed" -gt 0 ]; then
      echo "@@STEP:snapshots:ERROR:Failed to inspect $list_failed config(s)"
    elif [ "$plan_changed" -ne 0 ]; then
      echo "@@SNAPSHOT_PLAN_CHANGED"
      echo "@@STEP:snapshots:WARN:Snapshot plan changed — confirm updated plan"
    else
      for spec in "${APPROVED_ENTRIES[@]}"; do
        cfg="${spec%%:*}"
        approved_csv="${spec#*:}"
        [ -z "$approved_csv" ] && continue
        IFS=, read -r -a to_delete <<< "$approved_csv"
        echo "Config $cfg: deleting approved snapshots ${to_delete[*]}"
        for id in "${to_delete[@]}"; do
          if snapper -c "$cfg" delete --sync "$id" 2>&1; then
            deleted_total=$((deleted_total + 1))
          else
            failed_total=$((failed_total + 1))
            echo "Config $cfg: failed to delete #$id"
          fi
        done
      done
      if [ "$deleted_total" -gt 0 ] && command -v limine-snapper-sync >/dev/null 2>&1; then
        if ! limine-snapper-sync 2>&1; then
          sync_failed=1
          echo "limine-snapper-sync failed"
        fi
      fi
      if [ "$failed_total" -gt 0 ] && [ "$deleted_total" -eq 0 ]; then
        echo "@@STEP:snapshots:ERROR:Failed to delete $failed_total snapshot(s)"
      elif [ "$failed_total" -gt 0 ]; then
        echo "@@STEP:snapshots:WARN:Deleted $deleted_total, failed $failed_total ($preserved_total preserved)"
      elif [ "$sync_failed" -ne 0 ]; then
        echo "@@STEP:snapshots:WARN:Deleted $deleted_total, Limine sync failed"
      elif [ "$deleted_total" -gt 0 ]; then
        echo "@@STEP:snapshots:DONE:Deleted $deleted_total, preserved $preserved_total"
      elif [ "$preserved_total" -gt 0 ]; then
        echo "@@STEP:snapshots:DONE:Nothing to prune ($preserved_total preserved)"
      else
        echo "@@STEP:snapshots:DONE:No snapshots found"
      fi
    fi
  fi
else
  echo "@@STEP:snapshots:WARN:snapper not installed"
fi
)sh";
    }
    if (taskIds.contains("trim_health")) {
        script += R"sh(
echo "@@STEP:trim_health:START"
if command -v fstrim >/dev/null 2>&1; then
  fstrim -av 2>&1 || true
fi
warnings=()
if command -v btrfs >/dev/null 2>&1 && findmnt -n -o FSTYPE / 2>/dev/null | grep -qx 'btrfs'; then
  btrfs_out="$(btrfs device stats / 2>&1 || true)"
  echo "$btrfs_out"
  if echo "$btrfs_out" | awk '{if ($NF+0 > 0) bad=1} END {exit !bad}'; then
    warnings+=("Btrfs I/O errors")
  fi
fi
if ! pacman -Dk 2>&1; then
  warnings+=("pacman DB errors")
fi
failed=$(systemctl --failed --no-legend --no-pager 2>/dev/null | wc -l || echo 0)
if [ "$failed" -gt 0 ]; then
  warnings+=("$failed failed unit(s)")
fi
if [ "${#warnings[@]}" -eq 0 ]; then
  echo "@@STEP:trim_health:DONE:TRIM, Btrfs, DB & services OK"
else
  IFS=', '; echo "@@STEP:trim_health:WARN:${warnings[*]}"
fi
)sh";
    }
    return script;
}

QString Backend::buildPostUpdateScript() {
    return R"sh(set -u
# Run post-update user steps: AUR updates, pending Omarchy migrations, bar badge clear, and reboot check.
unset GOROOT GOBIN
if command -v yay >/dev/null 2>&1 && pacman -Qem >/dev/null 2>&1; then
  if yay -Qua >/dev/null 2>&1; then
    echo "Updating AUR packages..."
    yay -Sua --noconfirm --cleanafter --sudo pkexec --ignore gcc14,gcc14-libs 2>&1 || true
  fi
fi
if command -v omarchy-migrate >/dev/null 2>&1; then
  if omarchy-migrate --pending >/dev/null 2>&1; then
    echo "Running pending Omarchy migrations..."
    omarchy-migrate 2>&1 || true
  fi
fi
if command -v omarchy-shell >/dev/null 2>&1; then
  omarchy-shell -q omarchy.system-update clear 2>/dev/null || true
fi
running_kernel="$(uname -r)"
if [ ! -f "/usr/lib/modules/$running_kernel/modules.builtin" ] || [ -f "$HOME/.local/state/omarchy/reboot-required" ]; then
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

void Backend::cleanupRootScriptFile() {
    if (!m_rootScriptPath.isEmpty()) {
        QFile::remove(m_rootScriptPath);
        m_rootScriptPath.clear();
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

    cleanupRootScriptFile();
    QTemporaryFile tempFile(QDir::tempPath() + "/systemop-maintenance-XXXXXX.sh");
    tempFile.setAutoRemove(false);
    if (!tempFile.open()) {
        for (const QString &id : m_pendingRootIds)
            setTaskState(id, "error", tr("Failed to create temporary script"));
        finishMaintenance(false, tr("Could not create temporary maintenance script."));
        return;
    }
    tempFile.write(buildRootScript(m_pendingRootIds, m_approvedSnapshotPlan).toUtf8());
    tempFile.flush();
    m_rootScriptPath = tempFile.fileName();
    tempFile.close();

    // Register a human-readable reason for Omarchy's Polkit password dialog
    // so the prompt explains why SystemOP needs elevated privileges.
    const QString omarchyShell = QStandardPaths::findExecutable("omarchy-shell");
    if (!omarchyShell.isEmpty()) {
        QProcess::execute(omarchyShell, {
            "-q", "omarchy.polkit", "expect",
            QString("/bin/bash %1").arg(m_rootScriptPath),
            tr("SystemOP needs administrator access to run system maintenance")
        });
    }

    m_phase = 2;
    m_statusMessage = tr("Waiting for administrator authentication...");
    emit statusChanged();
    m_workerProcess.start(pkexec, {"/bin/bash", m_rootScriptPath});
}

void Backend::runPostUpdatePhase() {
    m_phase = 3;
    m_statusMessage = tr("Finalizing AUR, migrations, and status checks...");
    emit statusChanged();
    m_workerProcess.start("/bin/bash", {"-c", buildPostUpdateScript()});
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
    cleanupPlanScriptFile();
    cleanupRootScriptFile();
}

void Backend::finishMaintenance(bool cancelled, const QString &errorMsg) {
    m_running = false;
    m_phase = 0;
    cleanupRootScriptFile();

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
