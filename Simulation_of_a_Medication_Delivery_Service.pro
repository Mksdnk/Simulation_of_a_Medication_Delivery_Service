QT += widgets printsupport
CONFIG += c++17

SOURCES += \
    main.cpp \
    mainwindow.cpp \
    optimizationworker.cpp \
    warehouse.cpp \
    simulationengine.cpp \
    simulationrun.cpp \
    simulationjson.cpp

HEADERS += \
    mainwindow.h \
    optimizationworker.h \
    pharmacytypes.h \
    warehouse.h \
    simulationengine.h

FORMS += mainwindow.ui
RESOURCES += resources.qrc

# Windows EXE icon intentionally disabled for compatibility with Qt Creator MinGW / MSVC.
# The application window icon is still loaded from :/icons/brand_mark.png.
# A corrected square assets/app.ico is provided for optional future release builds.
# To embed it into the EXE, uncomment only after verifying your toolchain:
# win32:RC_ICONS = assets/app.ico

qnx: target.path = /tmp/$${TARGET}/bin
else: unix:!android: target.path = /opt/$${TARGET}/bin
!isEmpty(target.path): INSTALLS += target
