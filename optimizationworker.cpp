#include "optimizationworker.h"
void OptimizationWorker::run() {
    // A private engine prevents races with the engine in MainWindow.
    Pharmacy::SimulationEngine local;
    if (!local.loadFromJson(scenario_, &error_)) return;
    successful_ = local.optimize(&result_, &error_);
}
