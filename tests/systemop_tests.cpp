#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

class SystemOPTests : public QObject {
    Q_OBJECT

private slots:
    void backendHasSixDefaultTasks()
    {
        Backend backend;
        const QVariantList tasks = backend.tasks();
        QCOMPARE(tasks.size(), 6);
        QVERIFY(backend.hasSelectedTasks());
        for (const QVariant &v : tasks) {
            const QVariantMap t = v.toMap();
            const bool expected = t.value("id").toString() != "snapshots";
            QCOMPARE(t.value("enabled").toBool(), expected);
        }
    }

    void toggleTaskAndToggleAll()
    {
        Backend backend;
        backend.toggleTask(0);
        QCOMPARE(backend.tasks().at(0).toMap().value("enabled").toBool(), false);
        QVERIFY(backend.hasSelectedTasks());

        backend.toggleAllTasks();
        QCOMPARE(backend.tasks().at(0).toMap().value("enabled").toBool(), true);

        backend.toggleAllTasks();
        QVERIFY(!backend.hasSelectedTasks());
    }

    void formatBytesFormatsUnits()
    {
        QCOMPARE(Backend::formatBytes(-1), QString("—"));
        QVERIFY(Backend::formatBytes(512).endsWith(" B"));
        QVERIFY(Backend::formatBytes(2048).endsWith(" KB"));
        QVERIFY(Backend::formatBytes(5LL * 1024 * 1024).endsWith(" MB"));
        QVERIFY(Backend::formatBytes(3LL * 1024 * 1024 * 1024).endsWith(" GB"));
    }

    void scriptsContainRequestedStepsOnly()
    {
        const QString userScript = Backend::buildUserScript({"user_cache"});
        QVERIFY(userScript.contains("@@STEP:user_cache:START"));
        QVERIFY(userScript.contains("google-chrome/Default/Cache"));
        QVERIFY(userScript.contains("tracker3"));
        QVERIFY(userScript.contains("omarchy/image-selector"));
        QVERIFY(!userScript.contains("@@STEP:mise_update:START"));

        const QString updateScript = Backend::buildRootScript({"sys_update", "pkg_journal"});
        QVERIFY(updateScript.contains("@@STEP:sys_update:START"));
        QVERIFY(updateScript.contains("snapper -c root create -c number"));
        QVERIFY(updateScript.contains("omarchy-keyring"));
        QVERIFY(updateScript.contains("OMARCHY_UPDATE_PACMAN=1"));
        QVERIFY(updateScript.contains("pacman -Qdtq"));
        QVERIFY(updateScript.contains("paccache -rk0"));
        QVERIFY(updateScript.contains("--vacuum-time=7d --vacuum-size=50M"));

        const QStringList sanitized = Backend::sanitizeSnapperConfigs({"root", "bad;rm", "home", "root"});
        QCOMPARE(sanitized, QStringList({"root", "home"}));

        const QVariantList approved = Backend::sanitizeApprovedSnapshotPlan({
            QVariantMap{{"config", "home"}, {"mode", "requires_root"}, {"deleteIds", QStringList{"1"}}},
            QVariantMap{{"config", "root"}, {"mode", "readable"}, {"deleteIds", QStringList{"5", "bad", "3", "5"}}},
        });
        QCOMPARE(approved.size(), 1);
        QCOMPARE(approved.first().toMap().value("config").toString(), QString("root"));
        QCOMPARE(approved.first().toMap().value("deleteIds").toStringList(), QStringList({"3", "5"}));

        const QString planScript = Backend::buildSnapshotPlanScript({"root"});
        QVERIFY(planScript.contains("SELECTED_CONFIGS=('root')"));
        QVERIFY(planScript.contains("--columns number,cleanup,userdata"));
        QVERIFY(planScript.contains("important=yes"));
        QVERIFY(!planScript.contains("delete"));

        const QString rootScript = Backend::buildRootScript({"snapshots", "trim_health"}, approved);
        QVERIFY(rootScript.contains("@@STEP:snapshots:START"));
        QVERIFY(rootScript.contains("@@STEP:trim_health:START"));
        QVERIFY(!rootScript.contains("@@STEP:sys_update:START"));
        QVERIFY(rootScript.contains("APPROVED_ENTRIES=('root:3,5')"));
        QVERIFY(rootScript.contains("@@SNAPSHOT_PLAN_CHANGED"));
        QVERIFY(rootScript.contains("snapper --csvout -c \"$cfg\" list --columns number,cleanup,userdata"));
        QVERIFY(rootScript.contains("important=yes"));
        QVERIFY(rootScript.contains("if snapper -c \"$cfg\" delete --sync \"$id\""));
        QVERIFY(rootScript.contains("limine-snapper-sync"));
        QVERIFY(rootScript.contains("btrfs device stats /"));
        QVERIFY(rootScript.contains("pacman -Dk"));

        const QString postScript = Backend::buildPostUpdateScript();
        QVERIFY(postScript.contains("yay -Sua"));
        QVERIFY(postScript.contains("omarchy-migrate"));
        QVERIFY(postScript.contains("omarchy.system-update clear"));
        QVERIFY(postScript.contains("@@REBOOT_REQUIRED"));
    }

    void themeFallsBack()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsAccent()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        QFile colors(dir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write("accent = \"#112233\"\n");
        colors.close();

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
    }

    void themeFollowsHyprlandRounding()
    {
        QTemporaryDir dir;
        const QString response = dir.filePath("response.json"), command = dir.filePath("hyprctl");
        auto writeFile = [](const QString &path, const QByteArray &data) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
        };
        QVERIFY(writeFile(command, "#!/bin/sh\ncat '" + response.toUtf8() + "'\n"));
        QVERIFY(QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(writeFile(response, "{\"int\":0}"));

        Theme theme(dir.path(), nullptr, command);
        QCOMPARE(theme.radius(), 0);
        QVERIFY(writeFile(response, "{\"int\":6}"));
        QTRY_COMPARE(theme.radius(), 6);
    }

    void translatorFallsBackToEnglish()
    {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Refresh").isNull());
    }

    void translatorFollowsSwedishAndDanish()
    {
        QTemporaryDir dir;
        write(dir.path() + "/language", "sv\n");
        write(dir.path() + "/sv.json", R"({"Refresh": "Uppdatera", "%n failed": {"one": "%n misslyckad", "other": "%n misslyckade"}})");

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("sv"));
        QCOMPARE(translator.translate("Main", "Refresh"), QString("Uppdatera"));
        QCOMPARE(translator.translate("Main", "%n failed", nullptr, 1), QString("%n misslyckad"));
        QCOMPARE(translator.translate("Main", "%n failed", nullptr, 3), QString("%n misslyckade"));
    }

private:
    static void write(const QString &path, const QByteArray &contents)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }
};

QTEST_MAIN(SystemOPTests)
#include "systemop_tests.moc"
