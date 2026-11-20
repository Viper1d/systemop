QT += core gui quick quickcontrols2 testlib dbus
CONFIG += c++17 testcase
TARGET = systemop_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/backend.h ../src/theme.h ../src/translator.h
SOURCES += systemop_tests.cpp ../src/backend.cpp ../src/theme.cpp ../src/translator.cpp
