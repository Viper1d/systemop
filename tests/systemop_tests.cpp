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
        QCOMPARE(backend.tasks().size(), 6);
        QVERIFY(backend.hasSelectedTasks());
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
        QVERIFY(!userScript.contains("@@STEP:mise_update:START"));

        const QString rootScript = Backend::buildRootScript({"snapshots", "trim_health"});
        QVERIFY(rootScript.contains("@@STEP:snapshots:START"));
        QVERIFY(rootScript.contains("@@STEP:trim_health:START"));
        QVERIFY(!rootScript.contains("@@STEP:sys_update:START"));
        QVERIFY(rootScript.contains("snapper -c \"$cfg\" list --csvout --columns number"));
        QVERIFY(rootScript.contains("limine-snapper-sync"));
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
