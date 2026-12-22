#ifndef OPTIMIZATIONWORKER_H
#define OPTIMIZATIONWORKER_H
#include "simulationengine.h"
#include <QThread>
#include <QByteArray>
#include <QString>
class OptimizationWorker final : public QThread {
public:
    explicit OptimizationWorker(const QByteArray &scenario, QObject *parent = nullptr)
        : QThread(parent), scenario_(scenario) {}
    bool successful() const { return successful_; }
    QString errorText() const { return error_; }
    Pharmacy::OptimizationResult optimization() const { return result_; }
protected:
    void run() override;
private:
    QByteArray scenario_;
    bool successful_ = false;
    QString error_;
    Pharmacy::OptimizationResult result_;
};
#endif
