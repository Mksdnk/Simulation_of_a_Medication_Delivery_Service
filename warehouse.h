#ifndef WAREHOUSE_H
#define WAREHOUSE_H

#include "pharmacytypes.h"

#include <QHash>
#include <random>

namespace Pharmacy {

class Warehouse {
public:
    void reset(const QVector<Medicine> &medicines, const QHash<int, QVector<StockBatch>> &batches);

    const QVector<Medicine> &medicines() const { return medicines_; }
    const QVector<SupplyRequest> &supplyRequests() const { return supplyRequests_; }
    const Medicine *medicine(int id) const;

    QVector<ExpiredItem> expire(const QDate &date);
    QVector<ExpiredItem> damageRandomStock(std::mt19937 &random, double chancePercent);
    QVector<SupplyRequest> receive(int day, const QDate &date);
    QVector<SupplyRequest> requestSupplies(int day, std::mt19937 &random,
                                           double delayChancePercent = 0);
    QVector<AllocatedPart> allocate(int medicineId, int requested, const QDate &priceDate,
                                    const QDate &deliveryDate, double markupPercent);

    int available(int medicineId, const QDate &deliveryDate) const;
    int discountedAvailable(int medicineId, const QDate &priceDate,
                            const QDate &deliveryDate) const;
    QVector<StockStatus> stock(const QDate &date) const;
    QVector<StockBatch> batches(const QDate &date) const;

private:
    QVector<Medicine> medicines_;
    QHash<int, int> medicineIndex_;
    QHash<int, QVector<StockBatch>> batches_;
    QVector<SupplyRequest> supplyRequests_;
    int nextSupplyId_ = 1;
};

} // namespace Pharmacy

#endif // WAREHOUSE_H
