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

        const QStringList updateArgs = Backend::buildRootMaintenanceArgs({"sys_update", "pkg_journal"});
        QCOMPARE(updateArgs, QStringList({"--sys-update", "--pkg-journal"}));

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
        QVERIFY(planScript.contains("--columns number,active,default,cleanup,userdata"));
        QVERIFY(planScript.contains("detect_booted_snapshot"));
        QVERIFY(planScript.contains("important=yes"));
        QVERIFY(!planScript.contains("delete"));

        const QStringList rootArgs = Backend::buildRootMaintenanceArgs({"snapshots", "trim_health"}, approved);
        QCOMPARE(rootArgs, QStringList({"--snapshots-plan", "root:3,5", "--trim-health"}));

        QTemporaryDir userDir;
        const QString untrusted = userDir.filePath("fake-helper");
        QFile fake(untrusted);
        QVERIFY(fake.open(QIODevice::WriteOnly));
        fake.write("#!/bin/sh\n");
        fake.close();
        QVERIFY(QFile::setPermissions(untrusted, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QVERIFY(!Backend::isTrustedHelper(untrusted));
        QVERIFY(!Backend::isCompatibleHelper(untrusted, QStringLiteral("4")));
        QVERIFY(!Backend::isCompatibleHelper(untrusted, QStringLiteral("3")));
        QVERIFY(Backend::isTrustedHelper("/usr/bin/bash"));
        QVERIFY(!Backend::isCompatibleHelper("/usr/bin/bash", QStringLiteral("4")));
        QVERIFY(!Backend::isCompatibleHelper("/usr/bin/bash", QStringLiteral("3")));
        QVERIFY(!Backend::isCompatibleHelper("/usr/bin/bash", QStringLiteral("2")));

        const QString postScript = Backend::buildPostUpdateScript();
        QVERIFY(postScript.contains("is_repo_origin"));
        QVERIFY(postScript.contains("is_trusted_helper"));
        QVERIFY(postScript.contains("is_compatible_helper"));
        QVERIFY(postScript.contains("omarchy-pkg-aur-accessible"));
        QVERIFY(postScript.contains("yay -Sua"));
        QVERIFY(postScript.contains("omarchy-restart-shell"));
        QVERIFY(postScript.contains("omarchy-migrate"));
        QVERIFY(postScript.contains("post_ok"));
        QVERIFY(postScript.contains("--verify-boot"));
        QVERIFY(postScript.contains("boot_verified"));
        QVERIFY(postScript.contains("Boot verification failed — do not reboot"));
        QVERIFY(postScript.contains("omarchy.system-update clear"));
        QVERIFY(postScript.contains("@@STEP:sys_update:WARN:"));
        QVERIFY(postScript.contains("pacman -Qo"));
        QVERIFY(postScript.contains("Hyprland"));
        QVERIFY(postScript.contains("@@REBOOT_REQUIRED"));
        const int verifyIdx = postScript.indexOf(QStringLiteral("boot_verified=1"));
        const int verifyFlagIdx = postScript.indexOf(QStringLiteral("--verify-boot"));
        const int clearIdx = postScript.indexOf(QStringLiteral("omarchy.system-update clear"));
        const int rebootIdx = postScript.indexOf(QStringLiteral("@@REBOOT_REQUIRED"));
        QVERIFY(verifyIdx > 0 && verifyFlagIdx > verifyIdx);
        QVERIFY(clearIdx > verifyFlagIdx);
        QVERIFY(rebootIdx > verifyFlagIdx);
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
