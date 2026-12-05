#include "backend.h"

#include <QDir>
#include <QFile>
#include <QLocale>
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
    for (QProcess *proc : {&m_statsProcess, &m_workerProcess}) {
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(1000);
        }
    }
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
        return tr("Delete all Snapper snapshots except the latest and sync Limine boot entries");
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
    }
    emit tasksChanged();
}

void Backend::toggleAllTasks() {
    if (m_running)
        return;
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

QString Backend::buildRootScript(const QStringList &taskIds) {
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
        script += R"sh(
echo "@@STEP:snapshots:START"
if command -v snapper >/dev/null 2>&1; then
  deleted_total=0
  kept_label=""
  booted_snap="$(sed -n 's#.*rootflags=[^ ]*subvol=[^ ,]*/\.snapshots/\([0-9]*\)/snapshot.*#\1#p' /proc/cmdline 2>/dev/null || true)"
  mapfile -t CONFIGS < <(snapper --csvout list-configs 2>/dev/null | awk -F, 'NR>1 {print $1}')
  for cfg in "${CONFIGS[@]}"; do
    mapfile -t IDS < <(snapper --csvout -c "$cfg" list --columns number 2>/dev/null | awk -F, 'NR>1 && $1 ~ /^[0-9]+$/ && ($1+0) > 0 {print $1}' | sort -n)
    count=${#IDS[@]}
    if [ "$count" -gt 1 ]; then
      latest="${IDS[$((count-1))]}"
      to_delete=()
      for id in "${IDS[@]:0:$((count-1))}"; do
        if [ "$id" != "$latest" ] && [ "$id" != "$booted_snap" ] && [ "$id" != "0" ]; then
          to_delete+=("$id")
        fi
      done
      if [ "${#to_delete[@]}" -gt 0 ]; then
        echo "Config $cfg: keeping #$latest, deleting ${to_delete[*]}"
        snapper -c "$cfg" delete --sync "${to_delete[@]}" 2>&1 || true
        deleted_total=$((deleted_total + ${#to_delete[@]}))
      fi
      kept_label="#$latest"
    elif [ "$count" -eq 1 ]; then
      kept_label="#${IDS[0]}"
    fi
  done
  if command -v limine-snapper-sync >/dev/null 2>&1; then
    limine-snapper-sync 2>&1 || true
  fi
  if [ "$deleted_total" -gt 0 ]; then
    echo "@@STEP:snapshots:DONE:Deleted $deleted_total, kept $kept_label"
  elif [ -n "$kept_label" ]; then
    echo "@@STEP:snapshots:DONE:Already clean (kept $kept_label)"
  else
    echo "@@STEP:snapshots:DONE:No snapshots found"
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
    tempFile.write(buildRootScript(m_pendingRootIds).toUtf8());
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
}
