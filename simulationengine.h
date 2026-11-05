#ifndef SIMULATIONENGINE_H
#define SIMULATIONENGINE_H

#include "warehouse.h"

#include <QByteArray>
#include <QJsonObject>
#include <random>

namespace Pharmacy {

struct OptimizationResult {
    double markupPercent = 0;
    double cardDiscountPercent = 0;
    qint64 averageNetProfitKopecks = 0;
    int minimumCouriers = 0;
    int evaluatedCombinations = 0;
    int feasibleCombinations = 0;
    int repetitions = 0;
    int markupFrom = 0;
    int markupTo = 0;
    int markupStep = 0;
};

class SimulationEngine {
public:
    bool loadFromJson(const QByteArray &json, QString *error = nullptr);
    bool stepDay(QString *error = nullptr);
    bool runAll(QString *error = nullptr);
    bool optimize(OptimizationResult *result, QString *error = nullptr) const;

    bool isConfigured() const { return configured_; }
    bool isFinished() const { return configured_ && nextDay_ > settings_.days; }
    int nextDay() const { return nextDay_; }
    const SimulationSettings &settings() const { return settings_; }
    const Warehouse &warehouse() const { return warehouse_; }
    const QVector<Customer> &customers() const { return customers_; }
    const QVector<Order> &orders() const { return orders_; }
    const QVector<DayResult> &days() const { return days_; }
    int minimumCouriers() const;
    qint64 netProfitKopecks() const;
    qint64 writeOffKopecks() const;
    QJsonObject resultToJson() const;
    static QJsonObject optimizationToJson(const OptimizationResult &result);

private:
    bool makeRandomOrder(int day, const QDate &date, Order *order);
    Order makePlannedOrder(int day, const QDate &date, const Customer &customer,
                           const QVector<RegularPurchase> &purchases);
    void allocateAndPrice(Order *order, const QDate &date);
    void resetRun();
    void setError(QString *error, const QString &message) const;

    SimulationSettings settings_;
    QVector<Medicine> initialMedicines_;
    QHash<int, QVector<StockBatch>> initialBatches_;
    QVector<Customer> customers_;
    QJsonObject sourceJson_;
    Warehouse warehouse_;
    std::mt19937 random_;
    QVector<Order> orders_;
    QVector<DayResult> days_;
    QVector<int> pendingOrderIds_;
    int nextDay_ = 1;
    int nextOrderId_ = 1;
    bool configured_ = false;
    bool failed_ = false;
};

} // namespace Pharmacy

#endif // SIMULATIONENGINE_H
