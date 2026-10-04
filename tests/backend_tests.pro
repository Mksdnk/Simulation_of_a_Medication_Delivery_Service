QT += core
CONFIG += console c++17
CONFIG -= app_bundle
TEMPLATE = app
TARGET = backend_tests

INCLUDEPATH += ..
SOURCES += \
    backend_tests.cpp \
    ../warehouse.cpp \
    ../simulationengine.cpp \
    ../simulationrun.cpp \
    ../simulationjson.cpp

HEADERS += \
    ../pharmacytypes.h \
    ../warehouse.h \
    ../simulationengine.h
